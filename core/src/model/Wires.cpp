// @file Wires.cpp
// @brief Wire segments (T-129): normalizeWires and the connection queries behind edit.selectConnection.
#include "model/Wires.h"
#include <algorithm>
#include <cstdlib>
#include <map>
#include <set>
#include <utility>

namespace CircuitSimulator
{
	namespace
	{
		using Key = std::pair<int, int>;

		Key keyOf(const QPoint& p)
		{
			return { p.x(), p.y() };
		}

		// p lies on the segment a-b (end points included), as in the model's connectivity (rule 1).
		bool onSegment(const QPoint& p, const QPoint& a, const QPoint& b)
		{
			const qint64 cross = qint64(p.x() - a.x()) * (b.y() - a.y()) - qint64(p.y() - a.y()) * (b.x() - a.x());
			return cross == 0 && p.x() >= std::min(a.x(), b.x()) && p.x() <= std::max(a.x(), b.x()) && p.y() >= std::min(a.y(), b.y())
				&& p.y() <= std::max(a.y(), b.y());
		}

		bool strictlyInside(const QPoint& p, const QPoint& a, const QPoint& b)
		{
			return p != a && p != b && onSegment(p, a, b);
		}

		int sign(int value)
		{
			return (value > 0) - (value < 0);
		}

		// One wire while normalizing: its id and points.
		struct Piece
		{
			Id id = 0;
			std::vector<QPoint> points;
		};

		void sortById(std::vector<Piece>& pieces)
		{
			std::sort(pieces.begin(), pieces.end(), [](const Piece& a, const Piece& b) { return a.id < b.id; });
		}

		// Grid points where a pin or a label sits: a merge must not remove a wire point there.
		std::set<Key> fixedPoints(const Project& project, const Sheet& sheet)
		{
			std::set<Key> fixed;
			for (const Instance& instance : sheet.instances())
				if (const Definition* placed = project.definition(instance.definition))
					for (const PinDecl& pin : pinsOf(project, *placed))
						fixed.insert(keyOf(instance.pinPosition(pin)));
			for (const Label& label : sheet.labels())
				fixed.insert(keyOf(label.position));
			return fixed;
		}

		// Steps 1 and 2: polylines become segments (the first keeps the id), repeated points and zero-length wires go.
		bool splitPolylines(std::vector<Piece>& pieces, Id& next)
		{
			bool changed = false;
			std::vector<Piece> result;
			for (const Piece& piece : pieces)
			{
				std::vector<QPoint> points = piece.points;
				points.erase(std::unique(points.begin(), points.end()), points.end());
				if (points.size() != piece.points.size())
					changed = true;
				if (points.size() < 2)
				{
					changed = true;	// zero length: dropped
					continue;
				}
				result.push_back({ piece.id, { points[0], points[1] } });
				for (std::size_t k = 2; k < points.size(); ++k)
				{
					result.push_back({ next++, { points[k - 1], points[k] } });
					changed = true;
				}
			}
			sortById(result);
			pieces = std::move(result);
			return changed;
		}

		// Step 3: each segment is broken at every end of another segment strictly inside it; the piece at its first
		// point keeps the id, the others follow along the segment with new ids.
		bool breakAtEnds(std::vector<Piece>& pieces, Id& next)
		{
			std::map<int, std::set<int>> rows;		// y -> x of the ends on that row
			std::map<int, std::set<int>> columns;	// x -> y
			std::set<Key> ends;
			for (const Piece& piece : pieces)
				for (const QPoint& end : { piece.points.front(), piece.points.back() })
				{
					rows[end.y()].insert(end.x());
					columns[end.x()].insert(end.y());
					ends.insert(keyOf(end));
				}
			bool changed = false;
			std::vector<Piece> result;
			for (const Piece& piece : pieces)
			{
				const QPoint a = piece.points.front();
				const QPoint b = piece.points.back();
				std::vector<QPoint> cuts;
				if (a.y() == b.y())
				{
					const std::set<int>& row = rows[a.y()];
					for (auto it = row.upper_bound(std::min(a.x(), b.x())); it != row.end() && *it < std::max(a.x(), b.x()); ++it)
						cuts.emplace_back(*it, a.y());
				}
				else if (a.x() == b.x())
				{
					const std::set<int>& column = columns[a.x()];
					for (auto it = column.upper_bound(std::min(a.y(), b.y())); it != column.end() && *it < std::max(a.y(), b.y()); ++it)
						cuts.emplace_back(a.x(), *it);
				}
				else
				{
					for (const Key& end : ends)	// a diagonal (a file may hold one; edits refuse them)
						if (strictlyInside(QPoint(end.first, end.second), a, b))
							cuts.emplace_back(end.first, end.second);
				}
				if (cuts.empty())
				{
					result.push_back(piece);
					continue;
				}
				std::sort(cuts.begin(), cuts.end(), [&a](const QPoint& p, const QPoint& q) { return (p - a).manhattanLength() < (q - a).manhattanLength(); });
				std::vector<QPoint> chain{ a };
				chain.insert(chain.end(), cuts.begin(), cuts.end());
				chain.push_back(b);
				result.push_back({ piece.id, { chain[0], chain[1] } });
				for (std::size_t k = 2; k < chain.size(); ++k)
					result.push_back({ next++, { chain[k - 1], chain[k] } });
				changed = true;
			}
			sortById(result);
			pieces = std::move(result);
			return changed;
		}

		// Step 4: identical segments become one (the lowest id stays); then each segment, lowest id first, takes in the
		// collinear segment at each of its ends while exactly two ends meet there and no pin or label sits there.
		bool mergeCollinear(std::vector<Piece>& pieces, const std::set<Key>& fixed)
		{
			bool changed = false;
			{
				std::set<std::pair<Key, Key>> seen;
				std::vector<Piece> unique;
				for (const Piece& piece : pieces)
				{
					const Key a = keyOf(piece.points.front());
					const Key b = keyOf(piece.points.back());
					if (seen.insert(std::minmax(a, b)).second)
						unique.push_back(piece);
					else
						changed = true;
				}
				pieces = std::move(unique);
			}

			std::map<Key, std::vector<std::size_t>> endsAt;
			for (std::size_t k = 0; k < pieces.size(); ++k)
				for (const QPoint& end : { pieces[k].points.front(), pieces[k].points.back() })
					endsAt[keyOf(end)].push_back(k);
			std::vector<bool> alive(pieces.size(), true);
			const auto axis = [](const Piece& piece) {	// 1 horizontal, 2 vertical, 0 neither
				const QPoint& a = piece.points.front();
				const QPoint& b = piece.points.back();
				return a.y() == b.y() ? 1 : a.x() == b.x() ? 2 : 0;
			};
			for (std::size_t k = 0; k < pieces.size(); ++k)
			{
				if (!alive[k] || axis(pieces[k]) == 0)
					continue;
				for (bool grown = true; grown;)
				{
					grown = false;
					for (std::size_t side = 0; side < 2 && !grown; ++side)
					{
						const QPoint at = pieces[k].points[side];
						const QPoint other = pieces[k].points[1 - side];
						const Key key = keyOf(at);
						std::vector<std::size_t>& here = endsAt[key];
						if (here.size() != 2 || fixed.count(key))
							continue;
						const std::size_t j = here[0] == k ? here[1] : here[0];
						if (j == k || !alive[j] || axis(pieces[j]) != axis(pieces[k]))
							continue;
						const QPoint remote = pieces[j].points.front() == at ? pieces[j].points.back() : pieces[j].points.front();
						// End to end: the two segments leave the shared point in opposite directions.
						if (sign(remote.x() - at.x()) == sign(other.x() - at.x()) && sign(remote.y() - at.y()) == sign(other.y() - at.y()))
							continue;
						pieces[k].points[side] = remote;
						alive[j] = false;
						here.clear();
						std::vector<std::size_t>& there = endsAt[keyOf(remote)];
						std::replace(there.begin(), there.end(), j, k);
						grown = true;
						changed = true;
					}
				}
			}
			std::vector<Piece> result;
			for (std::size_t k = 0; k < pieces.size(); ++k)
				if (alive[k])
					result.push_back(std::move(pieces[k]));
			pieces = std::move(result);
			return changed;
		}
	}

	bool normalizeWires(const Project& project, Definition& definition, Id sheetId)
	{
		CS_MODEL_PROFILING_FUNCTION(CS_COLOR_STAGE_2);
		const Sheet* sheet = std::as_const(definition).sheet(sheetId);
		if (!sheet || sheet->kind != Sheet::Kind::Schematic)
			return false;
		std::vector<Piece> pieces;
		std::map<Id, const Wire*> before;
		for (const Wire& wire : sheet->wires())
		{
			pieces.push_back({ wire.id(), wire.points });
			before[wire.id()] = &wire;
		}
		sortById(pieces);
		const std::set<Key> fixed = fixedPoints(project, *sheet);

		Id next = definition.nextId();
		for (bool changed = true; changed;)
		{
			changed = splitPolylines(pieces, next);
			changed = breakAtEnds(pieces, next) || changed;
			changed = mergeCollinear(pieces, fixed) || changed;
		}

		// Apply the difference; the definition is touched only when there is one.
		std::map<Id, const std::vector<QPoint>*> after;
		for (const Piece& piece : pieces)
			after[piece.id] = &piece.points;
		std::vector<Id> removed;
		std::vector<std::pair<Id, const std::vector<QPoint>*>> changedPoints;
		std::vector<const Piece*> added;
		for (const auto& [id, wire] : before)
		{
			const auto found = after.find(id);
			if (found == after.end())
				removed.push_back(id);
			else if (*found->second != wire->points)
				changedPoints.emplace_back(id, found->second);
		}
		for (const Piece& piece : pieces)
			if (!before.count(piece.id))
				added.push_back(&piece);
		if (removed.empty() && changedPoints.empty() && added.empty())
			return false;
		for (const auto& [id, points] : changedPoints)
			definition.wire(id)->points = *points;
		for (Id id : removed)
			definition.remove(id);
		for (const Piece* piece : added)
		{
			Wire wire;
			wire.points = piece->points;
			definition.addWire(sheetId, wire, piece->id);
		}
		return true;
	}

	bool normalizeWires(const Project& project, Definition& definition)
	{
		bool changed = false;
		std::vector<Id> sheets;
		for (const Sheet& sheet : definition.sheets())
			sheets.push_back(sheet.id());
		for (Id sheet : sheets)
			changed = normalizeWires(project, definition, sheet) || changed;
		return changed;
	}

	std::vector<Id> connectedSegments(const Project& project, const Definition& definition, Id wire)
	{
		const Sheet* sheet = definition.sheetOf(wire);
		if (!sheet || !definition.wire(wire))
			return {};
		const std::set<Key> fixed = fixedPoints(project, *sheet);
		std::map<Key, std::vector<Id>> endsAt;
		std::map<Id, const Wire*> wires;
		for (const Wire& w : sheet->wires())
		{
			wires[w.id()] = &w;
			if (w.points.empty())
				continue;
			endsAt[keyOf(w.points.front())].push_back(w.id());
			if (w.points.size() > 1)
				endsAt[keyOf(w.points.back())].push_back(w.id());
		}
		// A point where the run goes on: exactly two wire ends, nothing else (no pin, label or segment through it).
		const auto passes = [&](const QPoint& p) {
			const Key key = keyOf(p);
			if (fixed.count(key) || endsAt[key].size() != 2)
				return false;
			for (const Wire& w : sheet->wires())
				for (std::size_t k = 1; k < w.points.size(); ++k)
					if (strictlyInside(p, w.points[k - 1], w.points[k]))
						return false;
			return true;
		};
		std::set<Id> run{ wire };
		std::vector<Id> open{ wire };
		while (!open.empty())
		{
			const Wire& w = *wires[open.back()];
			open.pop_back();
			if (w.points.empty())
				continue;
			for (const QPoint& end : { w.points.front(), w.points.back() })
			{
				if (!passes(end))
					continue;
				for (Id other : endsAt[keyOf(end)])
					if (run.insert(other).second)
						open.push_back(other);
			}
		}
		return std::vector<Id>(run.begin(), run.end());
	}

	namespace
	{
		// The items of `net` on `sheet`; `net` null: only the item itself (`element` or `pin`).
		SheetNet cutToSheet(const Sheet& sheet, const Net* net, Id element, const PinRef* pin)
		{
			std::set<Id> wires;
			std::set<Id> labels;
			std::set<Id> instances;
			for (const Wire& w : sheet.wires())
				wires.insert(w.id());
			for (const Label& l : sheet.labels())
				labels.insert(l.id());
			for (const Instance& i : sheet.instances())
				instances.insert(i.id());
			SheetNet result;
			if (!net)
			{
				if (pin)
					result.pins.push_back(*pin);
				else if (wires.count(element))
					result.wires.push_back(element);
				else
					result.labels.push_back(element);
				return result;
			}
			for (Id id : net->wires)
				if (wires.count(id))
					result.wires.push_back(id);
			for (const PinRef& ref : net->pins)
				if (instances.count(ref.instance))
					result.pins.push_back(ref);
			for (Id id : net->labels)
				if (labels.count(id))
					result.labels.push_back(id);
			std::sort(result.wires.begin(), result.wires.end());
			std::sort(result.pins.begin(), result.pins.end());
			std::sort(result.labels.begin(), result.labels.end());
			return result;
		}

		template<typename Holds>
		const Net* findNet(const std::vector<Net>& nets, Holds holds)
		{
			const auto found = std::find_if(nets.begin(), nets.end(), holds);
			return found == nets.end() ? nullptr : &*found;
		}
	}

	SheetNet sheetNet(const Project& project, const Definition& definition, Id element)
	{
		const Sheet* sheet = definition.sheetOf(element);
		const bool wire = definition.wire(element) != nullptr;
		if (!sheet || (!wire && !definition.label(element)))
			return {};
		const std::vector<Net> nets = definition.nets(project);
		const Net* net = findNet(nets, [element, wire](const Net& candidate) {
			const std::vector<Id>& ids = wire ? candidate.wires : candidate.labels;
			return std::find(ids.begin(), ids.end(), element) != ids.end();
		});
		return cutToSheet(*sheet, net, element, nullptr);
	}

	SheetNet sheetNet(const Project& project, const Definition& definition, const PinRef& pin)
	{
		const Sheet* sheet = definition.sheetOf(pin.instance);
		if (!sheet || !definition.instance(pin.instance))
			return {};
		const std::vector<Net> nets = definition.nets(project);
		const Net* net = findNet(nets, [&pin](const Net& candidate) { return std::find(candidate.pins.begin(), candidate.pins.end(), pin) != candidate.pins.end(); });
		return cutToSheet(*sheet, net, 0, &pin);
	}

	std::vector<Id> sheetNetWires(const Project& project, const Definition& definition, Id wire)
	{
		if (!definition.wire(wire))
			return {};
		return sheetNet(project, definition, wire).wires;
	}
}
