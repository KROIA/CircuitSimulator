// @file SymbolEdits.cpp
// @brief Move, scale, drawing order, group and ungroup of symbol shapes; text field keys (T-118).
#include "edit/SymbolEdits.h"
#include <QRegularExpression>
#include <algorithm>
#include <set>

namespace CircuitSimulator
{
	namespace
	{
		QPointF scaled(const QPointF& point, const QPointF& origin, double sx, double sy)
		{
			return QPointF(origin.x() + (point.x() - origin.x()) * sx, origin.y() + (point.y() - origin.y()) * sy);
		}

		// The valid indices of `indices` as flags over `count` shapes.
		std::vector<bool> flagsOf(const std::vector<std::size_t>& indices, std::size_t count)
		{
			std::vector<bool> flags(count, false);
			for (std::size_t index : indices)
				if (index < count)
					flags[index] = true;
			return flags;
		}

		std::vector<std::size_t> indicesOf(const std::vector<bool>& flags)
		{
			std::vector<std::size_t> indices;
			for (std::size_t k = 0; k < flags.size(); ++k)
				if (flags[k])
					indices.push_back(k);
			return indices;
		}
	}

	void translateShape(SymbolShape& shape, const QPointF& delta)
	{
		for (QPointF& point : shape.points)
			point += delta;
		shape.position += delta;
		if (shape.type == SymbolShape::Type::Group)
		{
			shape.pivot += delta;
			for (SymbolShape& inner : shape.shapes)
				translateShape(inner, delta);
		}
	}

	void scaleShape(SymbolShape& shape, const QPointF& origin, double sx, double sy)
	{
		for (QPointF& point : shape.points)
			point = scaled(point, origin, sx, sy);
		shape.position = scaled(shape.position, origin, sx, sy);
		shape.radius *= std::min(sx, sy);
		if (shape.size > 0)
			shape.size *= sy;
		if (shape.type == SymbolShape::Type::Group)
		{
			shape.pivot = scaled(shape.pivot, origin, sx, sy);
			for (SymbolShape& inner : shape.shapes)
				scaleShape(inner, origin, sx, sy);
		}
	}

	void translateText(SymbolText& text, const QPointF& delta)
	{
		text.position += delta;
	}

	void scaleText(SymbolText& text, const QPointF& origin, double sx, double sy)
	{
		text.position = scaled(text.position, origin, sx, sy);
		if (text.size > 0)
			text.size *= sy;
	}

	std::vector<std::size_t> reorderShapes(std::vector<SymbolShape>& shapes, const std::vector<std::size_t>& indices, ShapeOrder order)
	{
		std::vector<bool> moved = flagsOf(indices, shapes.size());
		const std::size_t count = shapes.size();
		switch (order)
		{
		case ShapeOrder::ToFront:
		case ShapeOrder::ToBack:
		{
			std::vector<SymbolShape> picked;
			std::vector<SymbolShape> others;
			for (std::size_t k = 0; k < count; ++k)
				(moved[k] ? picked : others).push_back(std::move(shapes[k]));
			const std::size_t pickedCount = picked.size();
			shapes.clear();
			if (order == ShapeOrder::ToBack)
			{
				shapes = std::move(picked);
				shapes.insert(shapes.end(), std::make_move_iterator(others.begin()), std::make_move_iterator(others.end()));
				moved.assign(count, false);
				std::fill(moved.begin(), moved.begin() + std::ptrdiff_t(pickedCount), true);
			}
			else
			{
				shapes = std::move(others);
				shapes.insert(shapes.end(), std::make_move_iterator(picked.begin()), std::make_move_iterator(picked.end()));
				moved.assign(count, false);
				std::fill(moved.end() - std::ptrdiff_t(pickedCount), moved.end(), true);
			}
			break;
		}
		case ShapeOrder::Forward:
			for (std::size_t k = count; k-- > 1;)
				if (moved[k - 1] && !moved[k])
				{
					std::swap(shapes[k - 1], shapes[k]);
					moved[k - 1] = false;
					moved[k] = true;
				}
			break;
		case ShapeOrder::Backward:
			for (std::size_t k = 1; k < count; ++k)
				if (moved[k] && !moved[k - 1])
				{
					std::swap(shapes[k - 1], shapes[k]);
					moved[k - 1] = true;
					moved[k] = false;
				}
			break;
		}
		return indicesOf(moved);
	}

	std::optional<std::size_t> groupShapes(std::vector<SymbolShape>& shapes, const std::vector<std::size_t>& indices, const QPointF& pivot)
	{
		const std::vector<std::size_t> valid = indicesOf(flagsOf(indices, shapes.size()));
		if (valid.size() < 2)
			return std::nullopt;
		SymbolShape group;
		group.type = SymbolShape::Type::Group;
		group.stroke.clear();	// a group draws nothing of its own
		group.pivot = pivot;
		for (std::size_t index : valid)
			group.shapes.push_back(shapes[index]);
		const std::size_t at = valid.back() - (valid.size() - 1);	// the topmost's place once the others are out
		for (std::size_t k = valid.size(); k-- > 0;)
			shapes.erase(shapes.begin() + std::ptrdiff_t(valid[k]));
		shapes.insert(shapes.begin() + std::ptrdiff_t(at), std::move(group));
		return at;
	}

	std::vector<std::size_t> ungroupShape(std::vector<SymbolShape>& shapes, std::size_t index)
	{
		if (index >= shapes.size() || shapes[index].type != SymbolShape::Type::Group || !shapes[index].rules.empty())
			return {};
		std::vector<SymbolShape> inner = std::move(shapes[index].shapes);
		shapes.erase(shapes.begin() + std::ptrdiff_t(index));
		std::vector<std::size_t> placed;
		for (std::size_t k = 0; k < inner.size(); ++k)
			placed.push_back(index + k);
		shapes.insert(shapes.begin() + std::ptrdiff_t(index), std::make_move_iterator(inner.begin()), std::make_move_iterator(inner.end()));
		return placed;
	}

	QString newTextKey(const Symbol& symbol, const QString& text)
	{
		static const QRegularExpression single(QString::fromLatin1(R"(^\{(\w+)\}$)"));
		const QRegularExpressionMatch match = single.match(text.trimmed());
		const QString base = match.hasMatch() ? match.captured(1) : QStringLiteral("text");
		std::set<QString> used;
		for (const SymbolText& field : symbol.texts)
			used.insert(field.key);
		QString key = base;
		for (int number = 2; used.count(key); ++number)
			key = base + QString::number(number);
		return key;
	}
}
