// @file Recorder.cpp
// @brief TraceRecorder (03 section 6, D-060 Q5): change-encoded append-only traces with a cap on the total points.
#include "simulation/Recorder.h"
#include <algorithm>
#include <cmath>

namespace CircuitSimulator
{
	namespace
	{
		constexpr double kTimeEpsilon = 1e-9;		// s; times this close count as the same (k x step against a typed time)
		constexpr std::size_t kInitialCapacity = 8;

		bool sameValue(const LiteralValue& a, const LiteralValue& b, double relativeTolerance)
		{
			if (a.index() != b.index())
				return false;
			if (const bool* on = std::get_if<bool>(&a))
				return *on == std::get<bool>(b);
			if (const double* x = std::get_if<double>(&a))
			{
				const double y = std::get<double>(b);
				if (relativeTolerance <= 0)
					return *x == y;
				return std::abs(*x - y) <= std::max(1e-12, relativeTolerance * std::max(std::abs(*x), std::abs(y)));
			}
			return std::get<QString>(a) == std::get<QString>(b);
		}
	}

	// ---- Trace ----------------------------------------------------------------

	const TracePoint* Trace::after(double time) const
	{
		return std::upper_bound(begin(), end(), time + kTimeEpsilon, [](double t, const TracePoint& point) { return t < point.time; });
	}

	std::optional<LiteralValue> Trace::valueAt(double time) const
	{
		const TracePoint* next = after(time);
		if (next == begin())
			return std::nullopt;
		return (next - 1)->value;
	}

	// ---- TraceRecorder -------------------------------------------------------------

	TraceRecorder::TraceRecorder(std::size_t traces)
		: m_stores(traces)
	{}

	std::size_t TraceRecorder::addTrace()
	{
		m_stores.emplace_back();
		return m_stores.size() - 1;
	}

	void TraceRecorder::removeTrace(std::size_t index)
	{
		m_points -= m_stores[index].size();
		m_stores.erase(m_stores.begin() + std::ptrdiff_t(index));
	}

	bool TraceRecorder::record(std::size_t index, double time, const LiteralValue& value, double relativeTolerance)
	{
		Store& store = m_stores[index];
		std::vector<TracePoint>& points = *store.points;
		if (points.size() > store.first && sameValue(points.back().value, value, relativeTolerance))
			return false;
		if (points.size() == points.capacity())
			compact(store, std::max(kInitialCapacity, 2 * store.size()));	// frames that read the old store keep it
		store.points->push_back({ time, value });
		++m_points;
		return true;
	}

	std::size_t TraceRecorder::Store::lastAtOrBefore(double time) const
	{
		const auto from = points->begin() + std::ptrdiff_t(first);
		const auto next = std::upper_bound(from, points->end(), time, [](double t, const TracePoint& point) { return t < point.time; });
		return next == from ? first : std::size_t(next - points->begin()) - 1;
	}

	void TraceRecorder::compact(Store& store, std::size_t capacity)
	{
		auto moved = std::make_shared<std::vector<TracePoint>>();
		moved->reserve(std::max(capacity, store.size()));
		moved->insert(moved->end(), store.points->begin() + std::ptrdiff_t(store.first), store.points->end());
		store.points = std::move(moved);
		store.first = 0;
	}

	bool TraceRecorder::enforceLimit()
	{
		if (m_points <= m_limit)
			return false;
		const std::size_t target = m_limit - m_limit / 8;
		// The points a cut at `time` leaves: each trace keeps its last point at or before it and everything later.
		const auto left = [this](double time)
		{
			std::size_t kept = 0;
			for (const Store& store : m_stores)
				kept += store.points->size() - store.lastAtOrBefore(time);
			return kept;
		};
		double low = 0;
		double high = 0;
		bool any = false;
		for (const Store& store : m_stores)
			if (store.size() > 0)
			{
				low = any ? std::min(low, store.points->at(store.first).time) : store.points->at(store.first).time;
				high = any ? std::max(high, store.points->back().time) : store.points->back().time;
				any = true;
			}
		if (!any)
			return false;
		// The earliest cut that leaves at most `target`: bisection on the time (left() falls as the time grows).
		if (left(high) <= target)
			for (int k = 0; k < 64 && high - low > kTimeEpsilon; ++k)
			{
				const double middle = (low + high) / 2;
				(left(middle) <= target ? high : low) = middle;
			}
		const std::size_t before = m_points;
		m_points = 0;
		for (Store& store : m_stores)
		{
			store.first = store.lastAtOrBefore(high);
			// A store that lost most of its points gives the memory back (frames keep the old one while they need it).
			if (store.first > 0 && store.size() < store.points->capacity() / 4)
				compact(store, std::max(kInitialCapacity, 2 * store.size()));
			m_points += store.size();
		}
		m_truncated = m_truncated || m_points < before;
		return m_points < before;
	}

	void TraceRecorder::truncate(double time)
	{
		for (Store& store : m_stores)
		{
			const auto from = store.points->begin() + std::ptrdiff_t(store.first);
			const auto cut = std::upper_bound(from, store.points->end(), time + kTimeEpsilon, [](double t, const TracePoint& point) { return t < point.time; });
			const std::size_t dropped = std::size_t(store.points->end() - cut);
			if (dropped == 0)
				continue;
			auto kept = std::make_shared<std::vector<TracePoint>>();
			kept->reserve(std::max(kInitialCapacity, 2 * std::size_t(cut - from)));
			kept->insert(kept->end(), from, cut);
			store.points = std::move(kept);
			store.first = 0;
			m_points -= dropped;
		}
	}

	void TraceRecorder::setLimit(std::size_t points)
	{
		m_limit = std::max<std::size_t>(points, 1);
	}

	Trace TraceRecorder::trace(std::size_t index) const
	{
		const Store& store = m_stores[index];
		return Trace(store.points, store.first, store.points->size());
	}
}
