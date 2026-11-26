// @file Recorder.h
// @brief Signal recording for the scope and the timing diagram (03-simulation-engine section 6, D-060 Q5; T-172):
// change-encoded traces in an append-only store that frames share without copying.
#pragma once

#include "CircuitSimulator_base.h"
#include "model/Definition.h"
#include <memory>
#include <optional>
#include <vector>

namespace CircuitSimulator
{
	// One change of a recorded signal: from `time` on (s, the time of the frame that first shows it) it has `value`.
	struct TracePoint
	{
		double time = 0.0;
		LiteralValue value;
	};

	// The points of one trace as one frame sees them, oldest first: a window of an append-only store that the recorder
	// shares with its frames. The recorder only appends behind the window and drops points by moving its own start, so
	// a frame reads its trace from any thread while the simulation goes on.
	class CIRCUIT_SIMULATOR_API Trace
	{
	public:
		Trace() = default;
		// The points [first, last) of `points` (which must hold that many).
		Trace(std::shared_ptr<const std::vector<TracePoint>> points, std::size_t first, std::size_t last)
			: m_points(std::move(points))
			, m_data(m_points && last > first ? m_points->data() + first : nullptr)
			, m_size(last > first ? last - first : 0)
		{}

		const TracePoint* begin() const { return m_data; }
		const TracePoint* end() const { return m_data + m_size; }
		std::size_t size() const { return m_size; }
		bool empty() const { return m_size == 0; }
		const TracePoint& operator[](std::size_t index) const { return m_data[index]; }
		const TracePoint& front() const { return m_data[0]; }
		const TracePoint& back() const { return m_data[m_size - 1]; }

		// The first point later than `time` (end() when none). Times within 1e-9 s of `time` count as `time`, so a
		// time computed as k x step matches the point of that step.
		const TracePoint* after(double time) const;
		// The value at `time`: that of the last point at or before it; nullopt before the first point.
		std::optional<LiteralValue> valueAt(double time) const;

	private:
		std::shared_ptr<const std::vector<TracePoint>> m_points;	// keeps the store alive
		const TracePoint* m_data = nullptr;
		std::size_t m_size = 0;
	};

	// The append-only stores of a set of traces (one writer: the simulation). A point is appended only when the value
	// differs from the trace's last point (numbers optionally within a relative tolerance). The total number of points
	// is capped: past the limit the oldest points are dropped (see record()).
	class CIRCUIT_SIMULATOR_API TraceRecorder
	{
	public:
		static constexpr std::size_t defaultLimit = 2000000;	// points over all traces (D-060 Q5)

		explicit TraceRecorder(std::size_t traces = 0);
		TraceRecorder(const TraceRecorder&) = delete;	// two writers must not share a store
		TraceRecorder& operator=(const TraceRecorder&) = delete;

		std::size_t traceCount() const { return m_stores.size(); }
		// A new, empty trace at the end; returns its index.
		std::size_t addTrace();
		// Removes trace `index`; the traces behind it move one index down. Frames keep the points they see.
		void removeTrace(std::size_t index);

		// Appends (time, value) to trace `index` unless it equals the last point; numbers equal within
		// `relativeTolerance` x the larger magnitude (at least 1e-12 absolute) count as equal. True when appended.
		// Times must not decrease. Call enforceLimit() after a batch of appends.
		bool record(std::size_t index, double time, const LiteralValue& value, double relativeTolerance = 0.0);
		// When the points exceed the limit, drops the oldest down to 7/8 of it: a cut time T is chosen and every trace
		// loses its points before the last one at or before T. So each trace keeps its value from T on, a trace that
		// never changed keeps its one point, and what is left is exact (only its start moves later). True when it
		// dropped points.
		bool enforceLimit();
		// Drops the points later than `time` (within 1e-9 s it counts as `time`) from every trace (a restored snapshot,
		// T-183). Frames keep the points they see: a trace that loses points moves to a new store.
		void truncate(double time);
		std::size_t limit() const { return m_limit; }
		void setLimit(std::size_t points);
		// Points over all traces.
		std::size_t points() const { return m_points; }
		// Points were dropped at least once.
		bool truncated() const { return m_truncated; }

		// The points of trace `index` as they are now.
		Trace trace(std::size_t index) const;

	private:
		struct Store
		{
			std::shared_ptr<std::vector<TracePoint>> points = std::make_shared<std::vector<TracePoint>>();
			std::size_t first = 0;	// points before it are dropped

			std::size_t size() const { return points->size() - first; }
			// Index of the last point at or before `time`, or `first` - 1 conceptually: returns `first` when none.
			std::size_t lastAtOrBefore(double time) const;
		};

		// Moves the live points of `store` into a new vector with room for growth (frames keep the old one).
		static void compact(Store& store, std::size_t capacity);

		std::vector<Store> m_stores;
		std::size_t m_limit = defaultLimit;
		std::size_t m_points = 0;
		bool m_truncated = false;
	};
}
