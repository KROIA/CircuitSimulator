// @file TraceRenderer.cpp
// @brief TraceRenderer: the timing diagram (lanes, time axis, cursors) and its SVG, PNG and CSV exports (T-173).
#include "render/TraceRenderer.h"
#include "simulation/Measurements.h"
#include "simulation/Runtime.h"
#include <QBuffer>
#include <QCoreApplication>
#include <QFileInfo>
#include <QFont>
#include <QFontMetricsF>
#include <QLocale>
#include <QPainter>
#include <QPolygonF>
#include <QSvgGenerator>
#include <algorithm>
#include <cmath>

namespace CircuitSimulator
{
	namespace
	{
		constexpr double kTimeEpsilon = 1e-9;	// s; times this close are one time
		constexpr int kFontPixels = 11;
		constexpr double kNamePadding = 8.0;	// px left and right of a name
		constexpr double kMinNameWidth = 90.0;
		constexpr double kMaxNameWidth = 240.0;
		constexpr double kBarInset = 5.0;		// px between a bar and its lane's top and bottom
		constexpr double kNumberInset = 6.0;
		constexpr double kCrossing = 3.0;		// px half-width of a choice crossing
		constexpr double kTickSpacing = 90.0;	// px, the least distance between two time ticks
		constexpr double kSnapPoints = 2000;	// a number lane with more points in total is not snapped to
		constexpr int kSvgUnitsPerInch = 96;

		QFont diagramFont()
		{
			QFont font(Theme::fontFamily());
			font.setPixelSize(kFontPixels);
			return font;
		}

		// The lane colours of a theme, in order.
		QColor laneColour(const Theme& theme, std::size_t lane)
		{
			const QColor colours[] = { theme.on, theme.n, theme.hl, theme.plus, theme.m, theme.peG, theme.l1, theme.lamp };
			return colours[lane % (sizeof(colours) / sizeof(colours[0]))];
		}

		double numberOf(const LiteralValue& value)
		{
			if (const double* number = std::get_if<double>(&value))
				return *number;
			if (const bool* on = std::get_if<bool>(&value))
				return *on ? 1.0 : 0.0;
			return 0.0;
		}

		QString choiceOf(const LiteralValue& value)
		{
			const QString* text = std::get_if<QString>(&value);
			return text ? *text : QString();
		}

		// The point in effect at `time` (the last at or before it); nullptr before the first.
		const TracePoint* pointAt(const Trace& trace, double time)
		{
			const TracePoint* next = trace.after(time);
			return next == trace.begin() ? nullptr : next - 1;
		}

		// A number with `digits` significant digits and no exponent (the digits before the point are all kept).
		QString significant(double value, int digits)
		{
			const double magnitude = std::abs(value);
			const int before = magnitude >= 1.0 ? int(std::floor(std::log10(magnitude))) + 1 : 1;
			QLocale locale;
			locale.setNumberOptions(QLocale::OmitGroupSeparator);
			return locale.toString(value, 'g', std::max(digits, before));
		}

		// "0.5 s", "12 s", "1.25 ms" for the axis and the readouts.
		QString timeText(double time)
		{
			return QLocale().toString(std::abs(time) < kTimeEpsilon ? 0.0 : time, 'g', 6) + QStringLiteral(" s");
		}

		QString numberText(double value, const QString& unit)
		{
			const QString text = QLocale().toString(std::abs(value) < 1e-12 ? 0.0 : value, 'g', 4);
			return unit.isEmpty() ? text : text + QLatin1Char(' ') + unit;
		}

		// Nice bounds of a number lane's scale: min and max of the values, rounded outwards to a step of 1, 2 or 5 x 10^n.
		std::pair<double, double> niceRange(double low, double high)
		{
			if (!(high > low))
			{
				const double pad = std::max(1.0, std::abs(low) * 0.1);
				return { low - pad, high + pad };
			}
			const std::vector<double> ticks = TraceRenderer::niceTicks(low, high, 4);
			const double step = ticks.size() >= 2 ? ticks[1] - ticks[0] : high - low;
			return { std::floor(low / step + kTimeEpsilon) * step, std::ceil(high / step - kTimeEpsilon) * step };
		}

		// A polyline of one lane, its points in pixel columns: where more than one point falls on a column (dense
		// numbers), the column keeps its first, lowest, highest and last y.
		class StepLine
		{
		public:
			StepLine(double left, double y)
			{
				m_points.push_back({ left, y });
				m_y = y;
			}

			// The value changes to `y` at `x`.
			void change(double x, double y, bool dense)
			{
				if (!dense)
				{
					m_points.push_back({ x, m_y });
					m_points.push_back({ x, y });
					m_y = y;
					return;
				}
				const double column = std::floor(x);
				if (column != m_column)
				{
					flush();
					m_column = column;
					m_entry = m_y;
					m_low = std::min(m_y, y);
					m_high = std::max(m_y, y);
				}
				else
				{
					m_low = std::min(m_low, y);
					m_high = std::max(m_high, y);
				}
				m_y = y;
			}

			const std::vector<QPointF>& finish(double right)
			{
				flush();
				m_points.push_back({ right, m_y });
				return m_points;
			}

		private:
			void flush()
			{
				if (std::isnan(m_column))
					return;
				m_points.push_back({ m_column, m_entry });
				m_points.push_back({ m_column, m_low });
				m_points.push_back({ m_column, m_high });
				m_points.push_back({ m_column, m_y });
				m_column = std::nan("");
			}

			std::vector<QPointF> m_points;
			double m_y = 0.0;
			double m_column = std::nan("");
			double m_entry = 0.0;
			double m_low = 0.0;
			double m_high = 0.0;
		};

		// A logic lane (T-201, D-065 Q6) from `start` (in effect at `left`) through the points before `stop`: the step line
		// in `colour` (a bit high at `top` while 1, low at `bottom` while 0; an int or real `number` scaled to `scale`), a
		// bit's high time filled; X as a hatched full-height bar in `warn` (the line breaks there), Z at mid-level.
		void paintLogicLane(QPainter& painter, const Theme& theme, const QColor& colour, const TraceRenderer::Layout& box, const TracePoint* start,
							const TracePoint* point, const TracePoint* stop, double left, double right, double top, double bottom, bool number,
							const std::pair<double, double>& scale, bool dense)
		{
			const double middle = (top + bottom) / 2;
			const auto unknown = [](const LiteralValue& value) {
				const QString* text = std::get_if<QString>(&value);
				return text && *text == QLatin1String("X");
			};
			const auto high = [number](const LiteralValue& value) { return !number && !std::holds_alternative<QString>(value) && numberOf(value) != 0.0; };
			const auto yOf = [&](const LiteralValue& value) {
				if (std::holds_alternative<QString>(value))
					return middle;	// Z
				if (!number)
					return numberOf(value) != 0.0 ? top : bottom;
				return bottom - (numberOf(value) - scale.first) / (scale.second - scale.first) * (bottom - top);
			};
			QColor fill = colour;
			fill.setAlpha(48);
			std::vector<std::pair<double, double>> hatches;	// x from, to
			std::vector<std::vector<QPointF>> runs;
			std::optional<StepLine> line;
			double unknownFrom = -1.0;
			double highFrom = high(start->value) ? left : -1.0;
			if (unknown(start->value))
				unknownFrom = left;
			else
				line.emplace(left, yOf(start->value));
			for (; point != stop; ++point)
			{
				const double x = box.xOf(point->time);
				const LiteralValue& value = point->value;
				if (highFrom >= 0 && !high(value))
				{
					painter.fillRect(QRectF(QPointF(highFrom, top), QPointF(x, bottom)), fill);
					highFrom = -1.0;
				}
				else if (highFrom < 0 && high(value))
					highFrom = x;
				if (unknown(value))
				{
					if (line)
					{
						runs.push_back(line->finish(x));
						line.reset();
						unknownFrom = x;
					}
					continue;
				}
				if (!line)
				{
					hatches.emplace_back(unknownFrom, x);
					line.emplace(x, yOf(value));
					continue;
				}
				line->change(x, yOf(value), dense);
			}
			if (highFrom >= 0)
				painter.fillRect(QRectF(QPointF(highFrom, top), QPointF(right, bottom)), fill);
			if (line)
				runs.push_back(line->finish(right));
			else
				hatches.emplace_back(unknownFrom, right);

			QColor shade = theme.warn;
			shade.setAlpha(40);
			const double height = bottom - top;
			for (const auto& [from, to] : hatches)
			{
				if (to <= from)
					continue;
				const QRectF bar(QPointF(from, top), QPointF(to, bottom));
				painter.fillRect(bar, shade);
				painter.save();
				painter.setClipRect(bar, Qt::IntersectClip);
				painter.setPen(QPen(theme.warn, 1));
				for (double x = from - height; x < to; x += 6)
					painter.drawLine(QPointF(x, bottom), QPointF(x + height, top));
				painter.restore();
				painter.setPen(QPen(theme.warn, 1.5));
				painter.drawLine(bar.topLeft(), bar.topRight());
				painter.drawLine(bar.bottomLeft(), bar.bottomRight());
			}
			painter.setPen(QPen(colour, 1.5));
			for (const std::vector<QPointF>& run : runs)
				painter.drawPolyline(run.data(), int(run.size()));
		}

		QString csvCell(const QString& text)
		{
			if (!text.contains(QLatin1Char(',')) && !text.contains(QLatin1Char('"')) && !text.contains(QLatin1Char('\r')) && !text.contains(QLatin1Char('\n')))
				return text;
			QString quoted = text;
			quoted.replace(QLatin1Char('"'), QStringLiteral("\"\""));
			return QLatin1Char('"') + quoted + QLatin1Char('"');
		}

		// A cell as trace.exportCsv writes it (valueText: true / false, 6 significant digits, the choice text).
		QString csvValue(const LiteralValue& value)
		{
			if (const bool* on = std::get_if<bool>(&value))
				return *on ? QStringLiteral("true") : QStringLiteral("false");
			if (const double* number = std::get_if<double>(&value))
				return QString::number(*number, 'g', 6);
			return std::get<QString>(value);
		}
	}

	// ---- Layout ------------------------------------------------------------------

	double TraceRenderer::Layout::xOf(double time) const
	{
		return plot.left() + (time - from) / (to - from) * plot.width();
	}

	double TraceRenderer::Layout::timeAt(double x) const
	{
		return from + (x - plot.left()) / plot.width() * (to - from);
	}

	int TraceRenderer::Layout::laneAt(double y) const
	{
		for (std::size_t k = 0; k < lanes.size(); ++k)
			if (y >= lanes[k].top() && y < lanes[k].bottom())
				return int(k);
		return -1;
	}

	// ---- TraceRenderer -------------------------------------------------------------

	TraceRenderer::TraceRenderer(std::vector<TimingLane> lanes, Theme::Kind theme)
		: m_lanes(std::move(lanes))
		, m_theme(Theme::get(theme))
	{
		for (const TimingLane& lane : m_lanes)
		{
			// A logic lane (T-201) by its net's type, not by its last point (which may be X or Z).
			if (lane.logic.isEmpty() || lane.trace.empty())
				m_kinds.push_back(kindOf(lane.trace));
			else
				m_kinds.push_back(lane.logic == QLatin1String("bit") ? LaneKind::Logic : LaneKind::Number);
		}
	}

	TraceRenderer::LaneKind TraceRenderer::kindOf(const Trace& trace)
	{
		if (trace.empty())
			return LaneKind::Empty;
		const LiteralValue& last = trace.back().value;
		if (std::holds_alternative<double>(last))
			return LaneKind::Number;
		if (std::holds_alternative<QString>(last))
			return LaneKind::Choice;
		return LaneKind::Bool;
	}

	int TraceRenderer::laneHeight(LaneKind kind)
	{
		return kind == LaneKind::Number ? kNumberHeight : kBarHeight;
	}

	int TraceRenderer::heightOf(LaneKind kind) const
	{
		return m_compact && kind == LaneKind::Number ? kCompactNumberHeight : laneHeight(kind);
	}

	int TraceRenderer::preferredHeight() const
	{
		int height = kTopMargin + kAxisHeight;
		for (const LaneKind kind : m_kinds)
			height += heightOf(kind);
		return height;
	}

	TraceRenderer::Layout TraceRenderer::layout(const QSizeF& size, const TimingView& view) const
	{
		Layout result;
		result.from = view.from;
		result.to = view.to > view.from ? view.to : view.from + 1.0;
		const QFontMetricsF metrics(diagramFont());
		double names = m_compact ? double(kCompactNameWidth) : kMinNameWidth;
		for (const TimingLane& lane : m_lanes)
			names = std::max(names, metrics.horizontalAdvance(lane.name) + 2 * kNamePadding);
		names = std::min(names, std::min(kMaxNameWidth, size.width() / 3));
		double y = kTopMargin;
		for (std::size_t k = 0; k < m_lanes.size(); ++k)
		{
			const double height = heightOf(m_kinds[k]);
			result.lanes.push_back(QRectF(0, y, size.width(), height));
			y += height;
		}
		// The plot reaches down to the axis even when the lanes do not fill the height.
		const double axisTop = std::max(y, size.height() - kAxisHeight);
		result.plot = QRectF(QPointF(names, kTopMargin), QPointF(std::max(names + 1, size.width() - kRightMargin), axisTop));
		result.axis = QRectF(names, axisTop, result.plot.width(), kAxisHeight);
		return result;
	}

	void TraceRenderer::paint(QPainter& painter, const QSizeF& size, const TimingView& view) const
	{
		CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		const Layout box = layout(size, view);
		const QFont font = diagramFont();
		const QFontMetricsF metrics(font);
		painter.save();
		painter.setFont(font);
		painter.fillRect(QRectF(QPointF(0, 0), size), m_theme.bg);
		// The highlighted lanes (T-232: the selected wire's net): the row tinted in the selection colour.
		QColor tint = m_theme.sel;
		tint.setAlpha(48);
		for (std::size_t k = 0; k < m_lanes.size() && k < box.lanes.size(); ++k)
			if (m_lanes[k].highlighted)
				painter.fillRect(QRectF(0, box.lanes[k].top(), size.width(), box.lanes[k].height()), tint);

		// Grid and axis.
		painter.setRenderHint(QPainter::Antialiasing, false);
		const int maxTicks = std::max(2, int(box.plot.width() / kTickSpacing));
		const std::vector<double> ticks = niceTicks(box.from, box.to, maxTicks);
		painter.setPen(QPen(m_theme.grid, 1));
		for (const double tick : ticks)
		{
			const double x = box.xOf(tick);
			painter.drawLine(QPointF(x, box.plot.top()), QPointF(x, box.plot.bottom()));
		}
		painter.setPen(QPen(m_theme.border, 1));
		for (const QRectF& lane : box.lanes)
			painter.drawLine(QPointF(0, lane.bottom()), QPointF(size.width(), lane.bottom()));
		painter.drawLine(QPointF(box.plot.left(), box.plot.top()), QPointF(box.plot.left(), box.axis.bottom()));
		painter.drawLine(QPointF(box.plot.left(), box.axis.top()), QPointF(box.plot.right(), box.axis.top()));
		painter.setPen(m_theme.label);
		for (const double tick : ticks)
		{
			const double x = box.xOf(tick);
			painter.drawLine(QPointF(x, box.axis.top()), QPointF(x, box.axis.top() + 4));
			const QString text = timeText(tick);
			const double width = metrics.horizontalAdvance(text);
			const double left = std::clamp(x - width / 2, box.plot.left(), size.width() - width - 2);
			painter.drawText(QPointF(left, box.axis.top() + 5 + metrics.ascent()), text);
		}

		// Names and, for numbers, the scale.
		const double end = std::min(view.end, box.to);
		std::vector<std::pair<double, double>> scales(m_lanes.size(), { 0.0, 1.0 });
		for (std::size_t k = 0; k < m_lanes.size(); ++k)
		{
			const QRectF& row = box.lanes[k];
			painter.setPen(m_theme.label);
			const QString name = metrics.elidedText(m_lanes[k].name, Qt::ElideMiddle, box.plot.left() - 2 * kNamePadding);
			if (m_kinds[k] != LaneKind::Number)
			{
				painter.drawText(QPointF(kNamePadding, row.center().y() + (metrics.ascent() - metrics.descent()) / 2), name);
				continue;
			}
			painter.drawText(QPointF(kNamePadding, row.top() + kNumberInset + metrics.ascent()), name);
			// The scale over the shown window (and the value at its start).
			const Trace& trace = m_lanes[k].trace;
			double low = std::numeric_limits<double>::infinity();
			double high = -low;
			const TracePoint* first = pointAt(trace, box.from);
			for (const TracePoint* point = first ? first : trace.begin(); point != trace.end() && point->time <= end + kTimeEpsilon; ++point)
			{
				if (std::holds_alternative<QString>(point->value))
					continue;	// X or Z on a logic lane (T-201)
				const double value = numberOf(point->value);
				low = std::min(low, value);
				high = std::max(high, value);
			}
			if (low > high)
				continue;
			scales[k] = niceRange(low, high);
			const QString top = numberText(scales[k].second, m_lanes[k].unit);
			const QString bottom = numberText(scales[k].first, m_lanes[k].unit);
			const double right = box.plot.left() - 4;
			painter.drawText(QPointF(right - metrics.horizontalAdvance(top), row.top() + kNumberInset + 2 * metrics.ascent() + 2), top);
			painter.drawText(QPointF(right - metrics.horizontalAdvance(bottom), row.bottom() - kNumberInset), bottom);
		}

		// Waveforms.
		painter.setClipRect(box.plot);
		painter.setRenderHint(QPainter::Antialiasing, true);
		const double right = std::min(box.plot.right(), box.xOf(end));
		for (std::size_t k = 0; k < m_lanes.size(); ++k)
		{
			const Trace& trace = m_lanes[k].trace;
			const QRectF& row = box.lanes[k];
			const QColor colour = laneColour(m_theme, k);
			const TracePoint* start = pointAt(trace, box.from);
			const TracePoint* point = trace.after(box.from);
			if (!start && point != trace.end())
				start = point++;	// the lane starts inside the window
			if (!start || end < box.from)
				continue;
			const double left = std::max(box.plot.left(), box.xOf(start->time));
			const std::size_t inside = std::size_t(trace.after(end) - point);
			const bool dense = double(inside) > box.plot.width();

			if (!m_lanes[k].logic.isEmpty())
			{
				const bool number = m_kinds[k] == LaneKind::Number;
				const double top = row.top() + (number ? kNumberInset + metrics.height() : kBarInset);
				const double bottom = row.bottom() - (number ? kNumberInset : kBarInset);
				paintLogicLane(painter, m_theme, colour, box, start, point, trace.after(end), left, right, top, bottom, number, scales[k], dense);
				continue;
			}

			if (m_kinds[k] == LaneKind::Choice)
			{
				// The top and the bottom edge of the bus, crossing at each change; no value: a line in the middle.
				const double top = row.top() + kBarInset;
				const double bottom = row.bottom() - kBarInset;
				const double middle = row.center().y();
				std::vector<QPointF> upper;
				std::vector<QPointF> lower;
				struct Segment
				{
					double left;
					double right;
					QString text;
				};
				std::vector<Segment> segments;
				QString text = choiceOf(start->value);
				double segmentLeft = left;
				const auto edgeOf = [&](const QString& value, bool up) { return value.isEmpty() ? middle : up ? top : bottom; };
				upper.push_back({ left, edgeOf(text, true) });
				lower.push_back({ left, edgeOf(text, false) });
				for (; point != trace.end() && point->time <= end + kTimeEpsilon; ++point)
				{
					const QString next = choiceOf(point->value);
					if (next == text)
						continue;
					const double x = box.xOf(point->time);
					const double half = std::min(kCrossing, std::max(0.0, (x - segmentLeft) / 2));
					upper.push_back({ x - half, edgeOf(text, true) });
					upper.push_back({ x, middle });
					upper.push_back({ x + kCrossing, edgeOf(next, true) });
					lower.push_back({ x - half, edgeOf(text, false) });
					lower.push_back({ x, middle });
					lower.push_back({ x + kCrossing, edgeOf(next, false) });
					segments.push_back({ segmentLeft, x, text });
					segmentLeft = x;
					text = next;
				}
				upper.push_back({ right, edgeOf(text, true) });
				lower.push_back({ right, edgeOf(text, false) });
				segments.push_back({ segmentLeft, right, text });
				painter.setPen(QPen(colour, 1.5));
				painter.drawPolyline(upper.data(), int(upper.size()));
				painter.drawPolyline(lower.data(), int(lower.size()));
				painter.setPen(m_theme.label);
				for (const Segment& segment : segments)
				{
					const double room = segment.right - segment.left - 2 * kCrossing - 4;
					if (segment.text.isEmpty() || room < metrics.horizontalAdvance(QStringLiteral("M")))
						continue;
					const QString shown = metrics.elidedText(segment.text, Qt::ElideRight, room);
					const double width = metrics.horizontalAdvance(shown);
					// Centred in the visible part of the segment.
					const double from = std::max(segment.left, box.plot.left());
					const double to = std::min(segment.right, box.plot.right());
					const double x = std::clamp((from + to - width) / 2, segment.left + kCrossing + 2, segment.right - kCrossing - 2 - width);
					painter.drawText(QPointF(x, middle + (metrics.ascent() - metrics.descent()) / 2), shown);
				}
				continue;
			}

			// Booleans and numbers: a step line.
			const bool number = m_kinds[k] == LaneKind::Number;
			const double top = row.top() + (number ? kNumberInset + metrics.height() : kBarInset);
			const double bottom = row.bottom() - (number ? kNumberInset : kBarInset);
			const double low = scales[k].first;
			const double high = scales[k].second;
			const auto yOf = [&](const LiteralValue& value) {
				if (!number)
					return numberOf(value) != 0.0 ? top : bottom;
				return bottom - (numberOf(value) - low) / (high - low) * (bottom - top);
			};
			StepLine line(left, yOf(start->value));
			double highFrom = !number && numberOf(start->value) != 0.0 ? left : -1.0;
			QColor fill = colour;
			fill.setAlpha(48);
			for (; point != trace.end() && point->time <= end + kTimeEpsilon; ++point)
			{
				const double x = box.xOf(point->time);
				const double y = yOf(point->value);
				line.change(x, y, dense);
				if (number)
					continue;
				if (y == top && highFrom < 0)
					highFrom = x;
				else if (y != top && highFrom >= 0)
				{
					painter.fillRect(QRectF(QPointF(highFrom, top), QPointF(x, bottom)), fill);
					highFrom = -1.0;
				}
			}
			if (highFrom >= 0)
				painter.fillRect(QRectF(QPointF(highFrom, top), QPointF(right, bottom)), fill);
			const std::vector<QPointF>& points = line.finish(right);
			painter.setPen(QPen(colour, 1.5));
			painter.drawPolyline(points.data(), int(points.size()));
		}
		painter.setClipping(false);
		paintCursors(painter, box, view.cursors);
		painter.restore();
	}

	void TraceRenderer::paintCursors(QPainter& painter, const Layout& layout, const std::vector<double>& cursors) const
	{
		const QFontMetricsF metrics(diagramFont());
		painter.save();
		painter.setFont(diagramFont());
		painter.setRenderHint(QPainter::Antialiasing, false);
		for (std::size_t k = 0; k < cursors.size() && k < 2; ++k)
		{
			if (!std::isfinite(cursors[k]))
				continue;	// not set
			const double x = layout.xOf(cursors[k]);
			if (x < layout.plot.left() - 0.5 || x > layout.plot.right() + 0.5)
				continue;
			const QColor colour = k == 0 ? m_theme.sel : m_theme.hl;
			painter.setPen(QPen(colour, 1));
			painter.drawLine(QPointF(x, layout.plot.top()), QPointF(x, layout.axis.bottom()));
			const QString label = QString::number(k + 1);
			const QRectF tag(x + 1, layout.plot.top(), metrics.horizontalAdvance(label) + 6, metrics.height());
			painter.fillRect(tag, colour);
			painter.setPen(m_theme.bg);
			painter.drawText(tag, Qt::AlignCenter, label);
		}
		if (cursors.size() >= 2 && std::isfinite(cursors[0]) && std::isfinite(cursors[1]))
			paintDelta(painter, layout, cursors[0], cursors[1]);
		painter.restore();
	}

	void TraceRenderer::paintDelta(QPainter& painter, const Layout& layout, double first, double second) const
	{
		constexpr double kHead = 5.0;	// px, an arrowhead's length
		const QFontMetricsF metrics(diagramFont());
		const double x1 = layout.xOf(std::min(first, second));
		const double x2 = layout.xOf(std::max(first, second));
		const double left = std::max(x1, layout.plot.left());
		const double right = std::min(x2, layout.plot.right());
		if (right < left)
			return;	// both cursors outside the plot on one side
		const double y = layout.plot.top() + 1.5 * metrics.height() + 2;	// below the cursor labels; the text box centred on it
		painter.save();
		painter.setRenderHint(QPainter::Antialiasing, true);
		if (right - left > 2 * kHead)
		{
			painter.setPen(QPen(m_theme.label, 1));
			painter.drawLine(QPointF(left, y), QPointF(right, y));
			painter.setPen(Qt::NoPen);
			painter.setBrush(m_theme.label);
			if (x1 >= layout.plot.left() - 0.5)
				painter.drawPolygon(QPolygonF({ QPointF(left, y), QPointF(left + kHead, y - kHead / 2), QPointF(left + kHead, y + kHead / 2) }));
			if (x2 <= layout.plot.right() + 0.5)
				painter.drawPolygon(QPolygonF({ QPointF(right, y), QPointF(right - kHead, y - kHead / 2), QPointF(right - kHead, y + kHead / 2) }));
		}
		const QString text = deltaText(second - first);
		const double width = metrics.horizontalAdvance(text) + 6;
		double x = (left + right - width) / 2;	// between the lines when it fits, else right of them, else left
		if (width > right - left - 2 * kHead)
			x = right + 4 + width <= layout.plot.right() ? right + 4 : left - 4 - width;
		x = std::clamp(x, layout.plot.left(), std::max(layout.plot.left(), layout.plot.right() - width));
		const QRectF box(x, y - metrics.height() / 2, width, metrics.height());	// interrupts the arrow between the lines
		QColor back = m_theme.bg;
		back.setAlpha(220);
		painter.fillRect(box, back);
		painter.setPen(m_theme.label);
		painter.drawText(box, Qt::AlignCenter, text);
		painter.restore();
	}

	QString TraceRenderer::valueText(std::size_t lane, double time) const
	{
		if (lane >= m_lanes.size())
			return QString();
		const TracePoint* point = pointAt(m_lanes[lane].trace, time);
		if (!point)
			return QStringLiteral("-");
		if (!m_lanes[lane].logic.isEmpty())	// T-201: 1, 0, the number, X, Z
		{
			if (const QString* text = std::get_if<QString>(&point->value))
				return *text;
			if (m_kinds[lane] == LaneKind::Number)
				return numberText(numberOf(point->value), QString());
			return numberOf(point->value) != 0.0 ? QStringLiteral("1") : QStringLiteral("0");
		}
		switch (m_kinds[lane])
		{
		case LaneKind::Number:
			return numberText(numberOf(point->value), m_lanes[lane].unit);
		case LaneKind::Choice:
			return choiceOf(point->value).isEmpty() ? QStringLiteral("-") : choiceOf(point->value);
		case LaneKind::Bool:
		case LaneKind::Logic:
		case LaneKind::Empty:
			break;
		}
		return numberOf(point->value) != 0.0 ? QStringLiteral("true") : QStringLiteral("false");
	}

	std::optional<double> TraceRenderer::nearestChange(double time, double tolerance) const
	{
		std::optional<double> best;
		for (std::size_t k = 0; k < m_lanes.size(); ++k)
		{
			const Trace& trace = m_lanes[k].trace;
			if (trace.size() < 2 || (m_kinds[k] == LaneKind::Number && double(trace.size()) > kSnapPoints))
				continue;
			// The first point is the start of the run, not a change.
			const TracePoint* next = std::max(trace.after(time - tolerance), trace.begin() + 1);
			for (const TracePoint* point = next; point != trace.end() && point->time <= time + tolerance; ++point)
				if (!best || std::abs(point->time - time) < std::abs(*best - time))
					best = point->time;
		}
		return best;
	}

	std::vector<double> TraceRenderer::niceTicks(double from, double to, int maxTicks)
	{
		std::vector<double> ticks;
		if (!(to > from))
			return ticks;
		maxTicks = std::max(2, maxTicks);
		const double rough = (to - from) / maxTicks;
		const double power = std::pow(10.0, std::floor(std::log10(rough)));
		double step = power;
		for (const double factor : { 1.0, 2.0, 5.0, 10.0 })
			if (factor * power >= rough * (1 - 1e-9))
			{
				step = factor * power;
				break;
			}
		const double first = std::ceil(from / step - 1e-9) * step;
		for (int k = 0;; ++k)
		{
			const double tick = first + k * step;
			if (tick > to + step * 1e-9)
				break;
			ticks.push_back(std::abs(tick) < step * 1e-9 ? 0.0 : tick);
		}
		return ticks;
	}

	QString TraceRenderer::durationText(double seconds)
	{
		const double magnitude = std::abs(seconds);
		if (magnitude < kTimeEpsilon)
			return QStringLiteral("0 s");
		if (magnitude >= 1.0)
			return significant(seconds, 4) + QStringLiteral(" s");
		if (magnitude >= 1e-3)
			return significant(seconds * 1e3, 4) + QStringLiteral(" ms");
		return significant(seconds * 1e6, 4) + QStringLiteral(" µs");
	}

	QString TraceRenderer::frequencyText(double hertz)
	{
		const double magnitude = std::abs(hertz);
		if (magnitude >= 1e6)
			return significant(hertz / 1e6, 4) + QStringLiteral(" MHz");
		if (magnitude >= 1e3)
			return significant(hertz / 1e3, 4) + QStringLiteral(" kHz");
		return significant(hertz, 4) + QStringLiteral(" Hz");
	}

	QString TraceRenderer::deltaText(double seconds)
	{
		QString text = QCoreApplication::translate("CircuitSimulator::TraceRenderer", "Δt = %1").arg(durationText(seconds));
		if (std::abs(seconds) >= kTimeEpsilon)
			text += QStringLiteral("   ") + QCoreApplication::translate("CircuitSimulator::TraceRenderer", "1/Δt = %1").arg(frequencyText(1.0 / std::abs(seconds)));
		return text;
	}

	TraceRenderer::Zoom TraceRenderer::zoomTime(double from, double width, double anchor, double factor, double end)
	{
		Zoom zoom;
		const double widest = std::max(kMinWindow, end);
		const double current = width > 0 ? width : widest;
		zoom.width = std::clamp(current * factor, kMinWindow, widest);
		zoom.from = anchor - (anchor - from) * zoom.width / current;
		zoom.from = std::clamp(zoom.from, 0.0, std::max(0.0, end - zoom.width));
		return zoom;
	}

	QByteArray TraceRenderer::svg(const QSize& size, const TimingView& view, const QString& title) const
	{
		CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		if (size.isEmpty())
			return QByteArray();
		QBuffer buffer;
		buffer.open(QIODevice::WriteOnly);
		QSvgGenerator generator;
		generator.setOutputDevice(&buffer);
		generator.setTitle(title);
		generator.setResolution(kSvgUnitsPerInch);
		generator.setSize(size);
		generator.setViewBox(QRect(QPoint(0, 0), size));
		QPainter painter(&generator);
		paint(painter, QSizeF(size), view);
		painter.end();
		return buffer.data();
	}

	QImage TraceRenderer::image(const QSize& size, const TimingView& view) const
	{
		CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		if (size.isEmpty())
			return QImage();
		QImage result(size, QImage::Format_ARGB32_Premultiplied);
		result.fill(m_theme.bg);
		QPainter painter(&result);
		paint(painter, QSizeF(size), view);
		painter.end();
		return result;
	}

	// ---- Free functions ---------------------------------------------------------------

	TimingLane timingLane(const Frame& frame, const SignalRef& ref, const QString& name)
	{
		TimingLane lane;
		lane.name = name;
		lane.unit = ref.kind == SignalRef::Kind::Potential ? QStringLiteral("V")
					: ref.kind == SignalRef::Kind::Current	 ? QStringLiteral("A")
					: ref.kind == SignalRef::Kind::Measure	 ? measurementUnit(ref.name)
															 : QString();
		if (const Trace* trace = frame.trace(ref))
			lane.trace = *trace;
		// A logic pin (T-201): its net's type, no unit.
		if (const int net = frame.logicNet(ref); net >= 0 && frame.model && std::size_t(net) < frame.model->logicNets.size())
		{
			lane.unit.clear();
			lane.logic = frame.model->logicNets[std::size_t(net)].type;
		}
		return lane;
	}

	QByteArray timingCsv(const std::vector<TimingLane>& lanes, const TimingView& view)
	{
		const double end = std::min(view.end, view.to);
		std::vector<double> times{ view.from };
		for (const TimingLane& lane : lanes)
			for (const TracePoint* point = lane.trace.after(view.from); point != lane.trace.end() && point->time <= end + kTimeEpsilon; ++point)
				times.push_back(point->time);
		std::sort(times.begin(), times.end());
		times.erase(std::unique(times.begin(), times.end(), [](double a, double b) { return b - a < kTimeEpsilon; }), times.end());

		QString text = QStringLiteral("time");
		for (const TimingLane& lane : lanes)
			text += QLatin1Char(',') + csvCell(lane.name);
		text += QStringLiteral("\r\n");
		for (const double time : times)
		{
			text += QString::number(std::abs(time) < kTimeEpsilon ? 0.0 : time, 'g', 12);
			for (const TimingLane& lane : lanes)
			{
				text += QLatin1Char(',');
				if (const std::optional<LiteralValue> value = lane.trace.valueAt(time))
					text += csvCell(csvValue(*value));
			}
			text += QStringLiteral("\r\n");
		}
		return text.toUtf8();
	}

	bool isTimingFile(const QString& path)
	{
		const QString suffix = QFileInfo(path).suffix().toLower();
		return suffix == QLatin1String("svg") || suffix == QLatin1String("png") || suffix == QLatin1String("csv");
	}

	QByteArray timingFileBytes(const QString& path, const std::vector<TimingLane>& lanes, const TimingView& view, int width)
	{
		const QString suffix = QFileInfo(path).suffix().toLower();
		QByteArray bytes;
		if (suffix == QLatin1String("csv"))
			bytes = timingCsv(lanes, view);
		else
		{
			const TraceRenderer renderer(lanes, Theme::Kind::Print);
			const QSize size(std::max(width, 200), renderer.preferredHeight());
			if (suffix == QLatin1String("svg"))
				bytes = renderer.svg(size, view, QFileInfo(path).completeBaseName());
			else if (suffix == QLatin1String("png"))
			{
				QBuffer buffer(&bytes);
				buffer.open(QIODevice::WriteOnly);
				renderer.image(size, view).save(&buffer, "PNG");
			}
		}
		return bytes;
	}
}
