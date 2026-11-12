// @file SheetRenderer.cpp
// @brief Renderer v0: paper and grid, wires and junction dots, stand-in symbols, tags.
#include "render/SheetRenderer.h"
#include "render/HitTest.h"
#include "Geometry.h"
#include <QFont>
#include <QPainter>
#include <QPolygonF>
#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace CircuitSimulator
{
	namespace
	{
		// Sizes in grid units, from the web app's pixels at 20 px per grid.
		constexpr double kPixel = 1.0 / 20.0;
		constexpr double kLineWidth = 2 * kPixel;
		constexpr double kJunctionRadius = 4 * kPixel;
		constexpr double kGridDot = 1.6 * kPixel;
		constexpr double kGridDotMajor = 3 * kPixel;
		constexpr int kTagPixels = 12;
		constexpr int kPinNamePixels = 9;	// terminal designations (bench symbols)
		constexpr double kTagGap = 6 * kPixel;

		using GridKey = std::pair<int, int>;

		GridKey keyOf(const QPoint& p)
		{
			return { p.x(), p.y() };
		}

		// p lies inside segment a-b, not at its ends (web app onSeg()).
		bool insideSegment(const QPoint& p, const QPoint& a, const QPoint& b)
		{
			if (p == a || p == b)
				return false;
			const QPoint ab = b - a;
			const QPoint ap = p - a;
			if (static_cast<long long>(ab.x()) * ap.y() != static_cast<long long>(ab.y()) * ap.x())
				return false;
			return p.x() >= std::min(a.x(), b.x()) && p.x() <= std::max(a.x(), b.x()) && p.y() >= std::min(a.y(), b.y())
				&& p.y() <= std::max(a.y(), b.y());
		}

		// How a net is stroked: a colour, and PE's yellow dashes on top.
		struct Stroke
		{
			QColor colour;
			bool pe = false;
		};

		// Potential colours of the grid points of one sheet in one frame.
		class Potentials
		{
		public:
			Potentials(const Theme& theme, const Frame* frame, const InstancePath& blockPath, Id sheet)
				: m_theme(theme)
				, m_frame(frame)
			{
				if (!frame || !frame->model)
					return;
				const std::vector<RuntimeModel::Node>& nodes = frame->model->nodes;
				for (std::size_t i = 0; i < nodes.size(); ++i)
					if (nodes[i].sheet == sheet && nodes[i].block == blockPath)
						m_nodes[keyOf(nodes[i].point)] = int(i);
			}

			// Edit mode: ink. Simulating: the colour of the potential label, else dead.
			Stroke at(const QPoint& p) const
			{
				if (!m_frame)
					return { m_theme.ink };
				const auto it = m_nodes.find(keyOf(p));
				const ElectricalSolution* electrical = m_frame->electrical.get();
				if (it == m_nodes.end() || !electrical || std::size_t(it->second) >= electrical->labels.size())
					return { m_theme.dead };
				const std::size_t node = std::size_t(it->second);
				QString label = electrical->labels[node];
				if (label.isEmpty() && node < electrical->nodes.size() && electrical->nodes[node].dc > 1)
					label = QStringLiteral("DC+");
				const QColor colour = m_theme.potential(label);
				if (!colour.isValid())
					return { m_theme.dead };
				return { colour, label == QLatin1String("PE") };
			}

		private:
			const Theme& m_theme;
			const Frame* m_frame;
			std::map<GridKey, int> m_nodes;
		};

		QPen linePen(const QColor& colour)
		{
			QPen pen(colour, kLineWidth);
			pen.setCapStyle(Qt::RoundCap);
			pen.setJoinStyle(Qt::RoundJoin);
			return pen;
		}

		// Strokes `draw` once, and for PE a second time in yellow dashes (web app strokeStyled()).
		template <typename Draw>
		void stroked(QPainter& painter, const Stroke& stroke, const Theme& theme, Draw draw)
		{
			painter.setPen(linePen(stroke.colour));
			draw();
			if (!stroke.pe)
				return;
			QPen dashes = linePen(theme.peY);
			dashes.setCapStyle(Qt::FlatCap);
			dashes.setDashPattern({ 3, 3 });	// 6 px on, 6 px off at a 2 px line
			painter.setPen(dashes);
			draw();
		}

		QRectF boundsOf(const std::vector<QPoint>& points)
		{
			QPolygonF polygon;
			for (const QPoint& p : points)
				polygon << QPointF(p);
			return polygon.boundingRect();
		}
	}

	SheetRenderer::SheetRenderer(const Project& project, const Definition& block, Id sheet, const Theme& theme)
		: m_project(project)
		, m_block(block)
		, m_sheet(sheet)
		, m_theme(theme)
	{}

	void SheetRenderer::setFrame(const Frame* frame, const InstancePath& blockPath)
	{
		m_frame = frame;
		m_blockPath = blockPath;
	}

	void SheetRenderer::paint(QPainter& painter, const QRectF& visible) const
	{
		CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		painter.save();
		painter.setRenderHint(QPainter::Antialiasing);

		// Layer 1: paper and grid, every 5th dot stronger.
		CS_RENDER_PROFILING_NONSCOPED_BLOCK("paper and grid", CS_COLOR_STAGE_2);
		painter.fillRect(visible, m_theme.bg);
		if (m_theme.showGrid && m_gridVisible)
		{
			const int x0 = int(std::floor(visible.left()));
			const int x1 = int(std::ceil(visible.right()));
			const int y0 = int(std::floor(visible.top()));
			const int y1 = int(std::ceil(visible.bottom()));
			for (int x = x0; x <= x1; ++x)
				for (int y = y0; y <= y1; ++y)
				{
					const double size = x % 5 == 0 && y % 5 == 0 ? kGridDotMajor : kGridDot;
					painter.fillRect(QRectF(x - size / 2, y - size / 2, size, size), m_theme.grid);
				}
		}
		CS_RENDER_PROFILING_END_BLOCK;

		const Sheet* sheet = m_block.sheet(m_sheet);
		if (!sheet)
		{
			painter.restore();
			return;
		}
		const Potentials potentials(m_theme, m_frame, m_blockPath, m_sheet);
		const QRectF margin = visible.adjusted(-1, -1, 1, 1);	// leads, dots and pens reach past the geometry

		// Layer 4: wires, coloured by the potential of their first point, and junction dots.
		CS_RENDER_PROFILING_NONSCOPED_BLOCK("wires", CS_COLOR_STAGE_2);
		for (const Wire& wire : sheet->wires())
		{
			if (wire.points.size() < 2 || !margin.intersects(boundsOf(wire.points).adjusted(0, 0, 0.001, 0.001)))
				continue;
			QPolygonF line;
			for (const QPoint& p : wire.points)
				line << QPointF(p);
			stroked(painter, potentials.at(wire.points.front()), m_theme, [&painter, &line]() { painter.drawPolyline(line); });
		}
		CS_RENDER_PROFILING_END_BLOCK;

		// Junction dots where 3+ connections meet (web app draw()): each segment end and each pin counts 1,
		// a segment end inside another segment counts 2 more.
		CS_RENDER_PROFILING_NONSCOPED_BLOCK("junction dots", CS_COLOR_STAGE_2);
		std::map<GridKey, int> degree;
		std::set<GridKey> ends;
		for (const Wire& wire : sheet->wires())
			for (std::size_t i = 1; i < wire.points.size(); ++i)
				for (const QPoint& p : { wire.points[i - 1], wire.points[i] })
				{
					++degree[keyOf(p)];
					ends.insert(keyOf(p));
				}
		for (const Instance& instance : sheet->instances())
			if (const Definition* definition = m_project.definition(instance.definition))
				for (const PinDecl& pin : definition->pins())
					++degree[keyOf(instance.pinPosition(pin))];
		for (const GridKey& end : ends)
		{
			const QPoint p(end.first, end.second);
			for (const Wire& wire : sheet->wires())
				for (std::size_t i = 1; i < wire.points.size(); ++i)
					if (insideSegment(p, wire.points[i - 1], wire.points[i]))
						degree[end] += 2;
		}
		painter.setPen(Qt::NoPen);
		for (const auto& [key, count] : degree)
		{
			const QPointF centre(key.first, key.second);
			if (count < 3 || !margin.contains(centre))
				continue;
			painter.setBrush(potentials.at(QPoint(key.first, key.second)).colour);
			painter.drawEllipse(centre, kJunctionRadius, kJunctionRadius);
		}
		painter.setBrush(Qt::NoBrush);
		CS_RENDER_PROFILING_END_BLOCK;

		// Layer 5: stand-in symbols, a box from the pin extents with a lead to every pin.
		CS_RENDER_PROFILING_NONSCOPED_BLOCK("symbols", CS_COLOR_STAGE_2);
		std::vector<std::pair<QRectF, QString>> tags;
		std::vector<std::pair<QRectF, QString>> pinNames;	// bench symbols only
		for (const Instance& instance : sheet->instances())
		{
			const QRectF box = standInBox(m_project, instance);
			if (!margin.intersects(box.adjusted(-1, -1, 1, 1)))
				continue;
			const Definition* definition = m_project.definition(instance.definition);
			if (definition)
				for (const PinDecl& pin : definition->pins())
				{
					const QPoint position = instance.pinPosition(pin);
					const QPointF end(std::clamp<double>(position.x(), box.left(), box.right()),
									  std::clamp<double>(position.y(), box.top(), box.bottom()));
					if (end != QPointF(position))
						stroked(painter, potentials.at(position), m_theme,
								[&painter, &position, &end]() { painter.drawLine(QPointF(position), end); });
				}

			bool on = false;
			if (m_frame)
			{
				SignalRef ref;
				ref.path = m_blockPath;
				ref.kind = SignalRef::Kind::Signal;
				ref.instance = instance.id();
				ref.name = QStringLiteral("on");
				const std::optional<SignalValue> value = m_frame->value(ref);
				const bool* flag = value ? std::get_if<bool>(&*value) : nullptr;
				on = flag && *flag;
			}
			QPen outline = linePen(definition ? m_theme.ink : m_theme.warn);	// a missing definition shows as a dashed placeholder
			if (!definition)
				outline.setStyle(Qt::DashLine);
			painter.setPen(outline);
			painter.setBrush(on ? m_theme.on : m_theme.fill);
			painter.drawRect(box);
			if (m_benchSymbols && definition)
			{
				// Five more strokes (diagonals, middle line, two ticks) and the first pin's name as a second text.
				const QPointF centre = box.center();
				const double dx = box.width() / 4;
				const double dy = box.height() / 4;
				painter.drawLine(box.topLeft(), box.bottomRight());
				painter.drawLine(box.topRight(), box.bottomLeft());
				painter.drawLine(QPointF(box.left(), centre.y()), QPointF(box.right(), centre.y()));
				painter.drawLine(QPointF(centre.x() - dx, box.top()), QPointF(centre.x() - dx, box.top() + dy));
				painter.drawLine(QPointF(centre.x() + dx, box.bottom()), QPointF(centre.x() + dx, box.bottom() - dy));
				if (!definition->pins().empty())
					pinNames.emplace_back(box, definition->pins().front().name);
			}

			if (const Device* device = m_textsVisible ? m_block.device(instance.device()) : nullptr)
				if (!device->tag.isEmpty())
					tags.emplace_back(box, device->tag);
		}
		painter.setBrush(Qt::NoBrush);
		CS_RENDER_PROFILING_END_BLOCK;

		// Layer 6: tags to the right of the box, upright. Text is laid out in web-app pixels and scaled to the grid.
		CS_RENDER_PROFILING_NONSCOPED_BLOCK("texts", CS_COLOR_STAGE_2);
		QFont font = painter.font();
		font.setPixelSize(kTagPixels);
		font.setWeight(QFont::DemiBold);
		painter.setFont(font);
		painter.setPen(m_theme.label);
		for (const auto& [box, tag] : tags)
		{
			painter.save();
			painter.translate(box.right() + kTagGap, box.center().y());
			painter.scale(kPixel, kPixel);
			painter.drawText(QRectF(0, -kTagPixels, 20 * kTagPixels, 2 * kTagPixels), Qt::AlignLeft | Qt::AlignVCenter, tag);
			painter.restore();
		}
		font.setPixelSize(kPinNamePixels);
		font.setWeight(QFont::Normal);
		painter.setFont(font);
		for (const auto& [box, name] : pinNames)
		{
			painter.save();
			painter.translate(box.left() - kTagGap, box.top());
			painter.scale(kPixel, kPixel);
			painter.drawText(QRectF(-10 * kPinNamePixels, -kPinNamePixels, 10 * kPinNamePixels, 2 * kPinNamePixels),
							 Qt::AlignRight | Qt::AlignVCenter, name);
			painter.restore();
		}
		CS_RENDER_PROFILING_END_BLOCK;

		painter.restore();
	}
}
