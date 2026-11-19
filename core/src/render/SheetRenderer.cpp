// @file SheetRenderer.cpp
// @brief The sheet renderer: paper and grid, frame and title block, sheet graphics and images, wires (bus nets thick)
// and junction dots, labels, symbols (blocks without one from
// their appearance, fan-outs from their pins, stand-in boxes for other parts without one), text fields, tags and
// terminal designations, simulation overlays and bus mismatch markers; and symbol thumbnails.
#include "render/SheetRenderer.h"
#include "model/Binding.h"
#include "model/Designation.h"
#include "model/Keys.h"
#include "render/BusNets.h"
#include "render/HitTest.h"
#include "render/Overlays.h"
#include "CrossReferenceLayout.h"
#include "Geometry.h"
#include "SymbolPainter.h"
#include <QBuffer>
#include <QCoreApplication>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QLineF>
#include <QLocale>
#include <QPaintEngine>
#include <QPainter>
#include <QPolygonF>
#include <QSvgGenerator>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <map>
#include <mutex>
#include <numeric>
#include <set>
#include <unordered_map>
#include <unordered_set>

namespace CircuitSimulator
{
	using namespace Painting;

	namespace
	{
		constexpr double kJunctionRadius = 4 * kPixel;
		constexpr double kGridDot = 1.6 * kPixel;
		constexpr double kGridDotMajor = 3 * kPixel;
		constexpr double kTagGap = 6 * kPixel;
		constexpr double kTerminalAlong = 11 * kPixel;	// terminal designation: along the lead from the pin
		constexpr double kTerminalAside = 6 * kPixel;	// and beside it
		constexpr double kSelectedWire = 4 * kPixel;	// selected wire width
		constexpr int kBackdropAlpha = 0x2a;			// selection backdrop, as the web app's colour + '2a'
		constexpr double kOverCurrentWidth = 6 * kPixel;	// the mark over an over-current segment
		constexpr double kOverCurrentAlpha = 0.6;
		constexpr double kWarningInset = 4 * kPixel;		// the warning sign: its centre from the top-right corner of the part
		constexpr double kWarningSize = 14 * kPixel;		// its side
		constexpr double kLinkWidth = 1.5 * kPixel;			// dashed link line from a selected coil to its contacts

		// The label of a contact without a device (web app drawComp()).
		QString unboundText()
		{
			return QCoreApplication::translate("CircuitSimulator::SheetRenderer", "unbound");
		}

		// The head of a contact mirror column (T-111) in `box`, with the painter's pen: a make contact (NO), a break
		// contact with its seat (NC), a main contact as a make contact with the arc of a main pole.
		void drawContactGlyph(QPainter& painter, const QRectF& box, CrossReferenceContact::Kind kind)
		{
			const double x = box.center().x();
			const double top = box.top();
			const double bottom = box.bottom();
			const double stub = box.height() / 4;
			painter.drawLine(QPointF(x, top), QPointF(x, top + stub));
			painter.drawLine(QPointF(x, bottom), QPointF(x, bottom - stub));
			if (kind == CrossReferenceContact::Kind::NormallyClosed)
			{
				painter.drawLine(QPointF(x, top + stub), QPointF(x + box.width() / 3, top + stub));
				painter.drawLine(QPointF(x, bottom - stub), QPointF(x + box.width() * 0.42, top + stub * 0.7));
				return;
			}
			painter.drawLine(QPointF(x, bottom - stub), QPointF(x - box.width() * 0.38, top + stub * 1.2));
			if (kind == CrossReferenceContact::Kind::Main)
			{
				const double radius = box.width() / 8;
				painter.drawArc(QRectF(x - radius, top + stub - radius, 2 * radius, 2 * radius), 180 * 16, 180 * 16);
			}
		}

		// The backdrop of an instance: its box grown by 4 px across and 2 px along, rounded.
		QRectF backdropOf(const QRectF& box)
		{
			return box.adjusted(-4 * kPixel, -2 * kPixel, 4 * kPixel, 2 * kPixel);
		}

		using GridKey = std::pair<int, int>;

		GridKey keyOf(const QPoint& p)
		{
			return { p.x(), p.y() };
		}

		quint64 packed(const QPoint& p)
		{
			return (quint64(quint32(p.x())) << 32) | quint32(p.y());
		}

		// Junction dots computed from scratch (see junctionDots()): one hash lookup per pin, segment end and grid step
		// of a segment, instead of every segment end against every segment.
		// ponytail: one lookup per grid step of a segment, as in Compile; a per-row/column index if wires get very long.
		std::vector<QPoint> computeJunctionDots(const Project& project, const Sheet& sheet)
		{
			struct Point
			{
				int degree = 0;
				bool end = false;	// a segment end
				bool wired = false;	// a wire touches it: a segment end, or a segment runs through
				int labels = 0;		// net labels and potentials (T-109)
				int pageReferences = 0;	// page references (I-017)
			};
			std::unordered_map<quint64, Point> points;
			for (const Wire& wire : sheet.wires())
				for (std::size_t i = 1; i < wire.points.size(); ++i)
					for (const QPoint& p : { wire.points[i - 1], wire.points[i] })
					{
						Point& point = points[packed(p)];
						++point.degree;
						point.end = true;
						point.wired = true;
					}
			for (const Instance& instance : sheet.instances())
				if (const Definition* definition = project.definition(instance.definition))
					for (const PinDecl& pin : pinsOf(project, *definition))
						++points[packed(instance.pinPosition(pin))].degree;
			for (const Label& label : sheet.labels())
				if (label.kind == Label::Kind::PageReference)
					++points[packed(label.position)].pageReferences;
				else if (label.kind != Label::Kind::Unknown)
					++points[packed(label.position)].labels;

			// A segment end or a label inside another segment: the segment's inner grid points (the lattice points
			// strictly between its ends, the same points as the web app's onSeg()). The segment counts 2 there.
			for (const Wire& wire : sheet.wires())
				for (std::size_t i = 1; i < wire.points.size(); ++i)
				{
					const QPoint& a = wire.points[i - 1];
					const QPoint& b = wire.points[i];
					const int steps = std::gcd(std::abs(b.x() - a.x()), std::abs(b.y() - a.y()));
					if (steps < 2)
						continue;
					const QPoint step((b.x() - a.x()) / steps, (b.y() - a.y()) / steps);
					for (int j = 1; j < steps; ++j)
					{
						const auto found = points.find(packed(a + step * j));
						if (found != points.end() && (found->second.end || found->second.labels > 0 || found->second.pageReferences > 0))
						{
							found->second.degree += 2;
							found->second.wired = true;
						}
					}
				}

			// A net label or potential carries its net on like a wire where a wire touches it (2), else it counts like a
			// pin (1). A page reference ends the wire on this sheet (its arrow tip shows where): it counts 1, so a wire
			// end with one draws no dot, a corner or a segment through it does (I-017).
			std::vector<QPoint> dots;
			for (const auto& [key, point] : points)
				if (point.degree + point.labels * (point.wired ? 2 : 1) + point.pageReferences >= 3)
					dots.emplace_back(int(qint32(quint32(key >> 32))), int(qint32(quint32(key & 0xffffffffu))));
			std::sort(dots.begin(), dots.end(), [](const QPoint& l, const QPoint& r)
					  { return l.x() < r.x() || (l.x() == r.x() && l.y() < r.y()); });
			return dots;
		}

		// An entry of the junctionDots() cache: one sheet with the revisions its dots were computed from.
		struct JunctionEntry
		{
			QUuid block;
			Id sheet = 0;
			std::vector<quint64> revisions;	// `block`, then every definition of the project in map order
			std::shared_ptr<const std::vector<QPoint>> dots;
		};
		constexpr std::size_t kJunctionCacheSize = 8;	// sheets kept; a view draws one, a session has a few open

		// Potential colours of the grid points of one sheet in one frame. A point of a bus net (T-080: one node per
		// member) has several potentials: it is drawn in ink, and only member 0 is kept as its node, so the members do
		// not overwrite each other; the members show their colours past the fan-out.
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
						note(nodes[i], int(i));
				for (const RuntimeModel::NodeAlias& alias : frame->model->aliases)	// a port's point inside a block
					if (alias.at.sheet == sheet && alias.at.block == blockPath)
						note(alias.at, alias.node);
			}

			// Edit mode: ink. Simulating: the net's style (netStyle()).
			Stroke at(const QPoint& p) const
			{
				if (!m_frame || m_bus.count(keyOf(p)) != 0)
					return { m_theme.ink };
				const auto it = m_nodes.find(keyOf(p));
				const ElectricalSolution* electrical = m_frame->electrical.get();
				if (it == m_nodes.end() || !electrical)
					return { m_theme.dead };
				const std::size_t node = std::size_t(it->second);
				const QString label = node < electrical->labels.size() ? electrical->labels[node] : QString();
				const NetworkSolver::Value potential = node < electrical->nodes.size() ? electrical->nodes[node] : NetworkSolver::Value();
				const NetStyle style = netStyle(m_theme, label, potential, m_frame->time);
				return { style.colour, style.pe, style.alpha };
			}

		private:
			void note(const RuntimeModel::Node& at, int node)
			{
				if (at.member != 0)
					m_bus.insert(keyOf(at.point));
				else
					m_nodes[keyOf(at.point)] = node;
			}

			const Theme& m_theme;
			const Frame* m_frame;
			std::map<GridKey, int> m_nodes;	// member 0
			std::set<GridKey> m_bus;		// points of a bus net
		};

		QRectF boundsOf(const std::vector<QPoint>& points)
		{
			QPolygonF polygon;
			for (const QPoint& p : points)
				polygon << QPointF(p);
			return polygon.boundingRect();
		}

		int quarterTurns(const Instance& instance)
		{
			return ((instance.rotation / 90) % 4 + 4) % 4;
		}

		// Numbers without trailing zeros.
		QString valueText(const SignalValue& value)
		{
			if (const bool* flag = std::get_if<bool>(&value))
				return *flag ? QStringLiteral("1") : QStringLiteral("0");
			if (const double* number = std::get_if<double>(&value))
				return QString::number(*number, 'g', 12);
			return std::get<QString>(value);
		}

		// A formula shows as typed, "=" and its text (T-071); its resolved value comes with T-072.
		QString valueText(const ParameterValue& value)
		{
			if (const Formula* formula = std::get_if<Formula>(&value))
				return QLatin1Char('=') + formula->text;
			return valueText(*literalOf(value));
		}

		// Replaces every "{name}" of `text` by lookup(name).
		template <typename Lookup>
		QString filled(const QString& text, Lookup lookup)
		{
			QString out;
			qsizetype i = 0;
			while (i < text.size())
			{
				const qsizetype open = text.indexOf(QLatin1Char('{'), i);
				const qsizetype close = open < 0 ? -1 : text.indexOf(QLatin1Char('}'), open + 1);
				if (close < 0)
				{
					out += text.mid(i);
					break;
				}
				out += text.mid(i, open - i);
				out += lookup(text.mid(open + 1, close - open - 1));
				i = close + 1;
			}
			return out;
		}

		// A piece of a wire or lead and the current along it, from `from` to `to` (layer 7).
		struct FlowPiece
		{
			QPointF from;
			QPointF to;
			NetworkSolver::Value current;
		};

		bool carries(const NetworkSolver::Value& current)
		{
			return std::abs(current.dc) + std::abs(current.ac) > Overlay::kFlowMinCurrent;
		}

		// Flow dots as stamps (I-018). QPainter strokes each point of a wide pen through the stroker and the rasterizer,
		// about 5 us a dot: 15 ms for the 2900 dots of a documented sheet at fit zoom. On a raster device under a plain,
		// uniform scale and translation, the dot is drawn once per sub-pixel phase (kStampPhases per device pixel in x
		// and y) into a small image, with the same pen and scale, and each dot copies the stamp of its phase 1:1 to its
		// device pixel; it sits at most 1 / (2 kStampPhases) pixel off the stroked dot. Stamps are kept per colour, pen
		// width and scale (a zoom step draws a new set, about 0.3 ms). False when the painter does not qualify (print,
		// SVG, a turned view, a dot over kMaxStampDiameter pixels): the caller strokes the points.
		constexpr int kStampPhases = 8;
		constexpr double kMaxStampDiameter = 48;	// device pixels
		constexpr std::size_t kStampSets = 4;
		std::atomic<bool> flowDotStampsOn{ true };

		bool drawFlowDotStamps(QPainter& painter, const QPen& pen, const std::vector<QPointF>& dots)
		{
			if (!flowDotStampsOn.load(std::memory_order_relaxed))
				return false;
			const QPaintEngine* engine = painter.paintEngine();
			const QTransform device = painter.deviceTransform();
			const double scale = device.m11();
			if (!engine || engine->type() != QPaintEngine::Raster || device.type() > QTransform::TxScale || device.m22() != scale || scale <= 0
				|| pen.widthF() * scale > kMaxStampDiameter)
				return false;
			if (dots.empty())
				return true;
			const int half = int(std::ceil(pen.widthF() * scale / 2)) + 2;	// the stamp's centre pixel, with room for the antialiasing
			const int side = 2 * half + 1;

			struct StampSet
			{
				QRgb colour = 0;
				double width = 0;
				double scale = 0;
				std::vector<QImage> stamps;	// row-major by phase: y * kStampPhases + x
			};
			static std::mutex mutex;
			static std::vector<StampSet> cache;	// most recently used first
			const std::lock_guard<std::mutex> lock(mutex);
			const QRgb colour = pen.color().rgba();
			auto found = std::find_if(cache.begin(), cache.end(), [&](const StampSet& set)
									  { return set.colour == colour && set.width == pen.widthF() && set.scale == scale; });
			if (found == cache.end())
			{
				CS_RENDER_PROFILING_BLOCK("flow dot stamps", CS_COLOR_STAGE_4);
				StampSet set{ colour, pen.widthF(), scale, {} };
				set.stamps.reserve(kStampPhases * kStampPhases);
				for (int y = 0; y < kStampPhases; ++y)
					for (int x = 0; x < kStampPhases; ++x)
					{
						QImage stamp(side, side, QImage::Format_ARGB32_Premultiplied);
						stamp.fill(Qt::transparent);
						QPainter drawn(&stamp);
						drawn.setRenderHint(QPainter::Antialiasing);
						drawn.translate(half + double(x) / kStampPhases, half + double(y) / kStampPhases);
						drawn.scale(scale, scale);
						drawn.setPen(pen);
						drawn.drawPoint(QPointF(0, 0));
						drawn.end();
						set.stamps.push_back(std::move(stamp));
					}
				cache.insert(cache.begin(), std::move(set));
				if (cache.size() > kStampSets)
					cache.pop_back();
				found = cache.begin();
			}
			else
				std::rotate(cache.begin(), found, found + 1);
			const std::vector<QImage>& stamps = cache.front().stamps;

			// Device pixels 1:1: undo the device pixel ratio the painter puts under its world transform.
			painter.save();
			painter.setWorldTransform((painter.worldTransform().inverted() * device).inverted());
			for (const QPointF& dot : dots)
			{
				const QPointF at = device.map(dot);
				int x = int(std::floor(at.x()));
				int y = int(std::floor(at.y()));
				int phaseX = int(std::lround((at.x() - x) * kStampPhases));
				int phaseY = int(std::lround((at.y() - y) * kStampPhases));
				if (phaseX == kStampPhases)
				{
					phaseX = 0;
					++x;
				}
				if (phaseY == kStampPhases)
				{
					phaseY = 0;
					++y;
				}
				painter.drawImage(QPoint(x - half, y - half), stamps[std::size_t(phaseY * kStampPhases + phaseX)]);
			}
			painter.restore();
			return true;
		}

		// Keys of the layer-6 texts (I-018): an instance's texts by its id and a part number; a cross-reference text by
		// its index in the CrossReferenceLayout (the layout is part of the StaticLayerCache key).
		constexpr quint64 kTagText = 1;				// stand-in tag
		constexpr quint64 kUnboundText = 2;			// stand-in "unbound"
		constexpr quint64 kUnknownText = 3;			// placeholder "?"
		constexpr quint64 kPinNameText = 4;			// bench pin name
		constexpr quint64 kSymbolTagText = 5;		// the tag of a symbol without a {tag} field
		constexpr quint64 kFieldText = 0x100;		// + the field's index
		constexpr quint64 kTerminalText = 0x8000;	// + the pin's index

		quint64 textKey(Id instance, quint64 part)
		{
			return (quint64(instance) << 20) | part;
		}

		quint64 referenceTextKey(std::size_t index)
		{
			return (quint64(1) << 63) | quint64(index);
		}

		// True when a text template may show a signal (any name instanceText() does not fill from the tag, a port's
		// pin name or a parameter): its text changes with the frame.
		bool liveTemplate(const Project& project, const Definition& block, const Instance& instance, const Definition* definition, const QString& text)
		{
			bool live = false;
			filled(text, [&](const QString& name)
				   {
					   const bool fixed = name == QLatin1String("tag")
						   || (name == Keys::kName && definition && definition->kind() == Definition::Kind::Part && definition->behaviour == Keys::kPort
							   && pinOf(project, block, instance.id()))
						   || instance.parameters.count(name) != 0 || (definition && definition->parameter(name));
					   live = live || !fixed;
					   return QString();
				   });
			return live;
		}

	}

	namespace Painting
	{
		// What paintDynamic() draws before the texts of layer 6 (stage 0) and, after them, before the cross-reference texts
		// (stage 1: labels and contact mirrors), in sheet coordinates (I-018): boxes, boxes with the exact region inside
		// (a stroked or filled outline), or everywhere. Kept in a grid of cells; independent of the view, so the
		// caller grows the box it asks for by the antialiasing reach of both sides.
		class Occupancy
		{
		public:
			void add(const QRectF& box, int stage = 0, QPainterPath region = QPainterPath())
			{
				if (box.isNull())
					return;
				const std::uint32_t index = std::uint32_t(m_entries.size());
				m_entries.push_back({ box, std::move(region), stage });
				forCells(box, [&](quint64 cell) { m_cells[cell].push_back(index); });
			}

			void addEverywhere()
			{
				m_everywhere = true;
			}

			// True when something of a stage up to `stage` touches `box`.
			bool hits(const QRectF& box, int stage = 0) const
			{
				if (m_everywhere)
					return true;
				bool hit = false;
				forCells(box, [&](quint64 cell)
						 {
							 const auto found = m_cells.find(cell);
							 if (hit || found == m_cells.end())
								 return;
							 for (const std::uint32_t index : found->second)
							 {
								 const Entry& entry = m_entries[index];
								 if (entry.stage <= stage && entry.box.intersects(box) && (entry.region.isEmpty() || entry.region.intersects(box)))
								 {
									 hit = true;
									 return;
								 }
							 }
						 });
				return hit;
			}

		private:
			static constexpr double kCell = 2.0;	// grid units

			struct Entry
			{
				QRectF box;
				QPainterPath region;	// empty: the whole box
				int stage = 0;
			};

			template <typename Visit>
			static void forCells(const QRectF& box, Visit visit)
			{
				const int left = int(std::floor(box.left() / kCell));
				const int right = int(std::floor(box.right() / kCell));
				const int top = int(std::floor(box.top() / kCell));
				const int bottom = int(std::floor(box.bottom() / kCell));
				for (int x = left; x <= right; ++x)
					for (int y = top; y <= bottom; ++y)
						visit((quint64(quint32(x)) << 32) | quint32(y));
			}

			std::vector<Entry> m_entries;
			std::unordered_map<quint64, std::vector<std::uint32_t>> m_cells;
			bool m_everywhere = false;
		};
	}

	namespace
	{
		// Where a symbol shape may draw while its rules run (I-018), in symbol coordinates: the outline grown by half the
		// line width, an image's corners, a text's box (texts stay upright, so their sheet box is turned back into the
		// symbol); widened by every offset and scale its state rules can reach and, with a rotation rule, to the circle
		// around the pivot. A proportional or rate rule on the offset or scale may go anywhere: `unbounded`.
		struct Reach
		{
			QRectF box;
			double textExtent = 0.0;	// the largest text box diagonal inside: an upright text moves but does not turn or scale
			bool unbounded = false;
		};

		// The orientation of an instance: symbol to sheet without the move (as the painter draws symbols).
		QTransform orientationOf(int turns, bool mirrored)
		{
			QTransform orientation;
			orientation.rotate(90.0 * turns);
			if (mirrored)
				orientation.scale(-1, 1);
			return orientation;
		}

		// The values a rule on `target` can take: the drawn value and those of its states; nullopt when not bounded.
		std::optional<std::vector<QPointF>> pointsOf(const SymbolShape& shape, SymbolRule::Target target, const QPointF& drawn)
		{
			std::vector<QPointF> points{ drawn };
			for (const SymbolRule& rule : shape.rules)
			{
				if (rule.target != target)
					continue;
				if (rule.kind != SymbolRule::Kind::State)
					return std::nullopt;
				for (const SymbolState& state : rule.states)
					if (const QPointF* point = std::get_if<QPointF>(&state.value))
						points.push_back(*point);
			}
			return points;
		}

		Reach shapeReach(const SymbolShape& shape, int turns, bool mirrored)
		{
			Reach reach;
			switch (shape.type)
			{
			case SymbolShape::Type::Group:
				for (const SymbolShape& child : shape.shapes)
				{
					const Reach inner = shapeReach(child, turns, mirrored);
					reach.box |= inner.box;
					reach.textExtent = std::max(reach.textExtent, inner.textExtent);
					reach.unbounded = reach.unbounded || inner.unbounded;
				}
				break;
			case SymbolShape::Type::Text:
			{
				// The anchor and angle as SymbolDrawer::drawText() turns them; measured at the origin, turned back.
				double angle = 0.0;
				TextAnchor anchor = orientAnchor(shape.anchor, turns, mirrored);
				if (shape.angle != 0.0)
				{
					angle = uprightAngle((mirrored ? -shape.angle : shape.angle) + 90.0 * turns);
					anchor = shape.anchor;
				}
				const double size = shape.size > 0 ? shape.size : kShapeTextSize;
				const double grow = kPixel;
				const QRectF box = uprightTextBox(QPointF(), shape.text, anchor, size, shape.bold ? QFont::Bold : QFont::Normal, angle)
									   .adjusted(-grow, -grow, grow, grow);
				reach.box = orientationOf(turns, mirrored).inverted().mapRect(box).translated(shape.position);
				reach.textExtent = std::hypot(box.width(), box.height());
				break;
			}
			case SymbolShape::Type::Image:
				if (shape.points.size() >= 2)
					reach.box = QRectF(shape.points[0], shape.points[1]).normalized().adjusted(-kPixel, -kPixel, kPixel, kPixel);
				break;
			case SymbolShape::Type::Unknown:
				break;
			default:
			{
				const double half = (shape.width > 0 ? shape.width : kLineWidth) / 2;
				reach.box = shapeOutline(shape).boundingRect().adjusted(-half, -half, half, half);
				break;
			}
			}
			if (shape.rules.empty() || reach.box.isNull() || reach.unbounded)
				return reach;

			// As SymbolDrawer::draw(): scaled and turned around the pivot, then moved.
			const QPointF pivot = shape.type == SymbolShape::Type::Group ? shape.pivot : QPointF();
			const std::optional<std::vector<QPointF>> scales = pointsOf(shape, SymbolRule::Target::Scale, QPointF(1, 1));
			const std::optional<std::vector<QPointF>> offsets = pointsOf(shape, SymbolRule::Target::Offset, QPointF());
			if (!scales || !offsets)
			{
				reach.unbounded = true;
				return reach;
			}
			QRectF scaled;
			for (const QPointF& scale : *scales)
			{
				QTransform around;
				around.translate(pivot.x(), pivot.y());
				around.scale(scale.x(), scale.y());
				around.translate(-pivot.x(), -pivot.y());
				scaled |= around.mapRect(reach.box);
			}
			if (scales->size() > 1)
				scaled.adjust(-reach.textExtent, -reach.textExtent, reach.textExtent, reach.textExtent);
			if (std::any_of(shape.rules.begin(), shape.rules.end(), [](const SymbolRule& rule) { return rule.target == SymbolRule::Target::Rotation; }))
			{
				double radius = 0;
				for (const QPointF& corner : { scaled.topLeft(), scaled.topRight(), scaled.bottomLeft(), scaled.bottomRight() })
					radius = std::max(radius, std::hypot(corner.x() - pivot.x(), corner.y() - pivot.y()));
				radius += reach.textExtent;
				scaled = QRectF(pivot - QPointF(radius, radius), QSizeF(2 * radius, 2 * radius));
			}
			reach.box = QRectF();
			for (const QPointF& offset : *offsets)
				reach.box |= scaled.translated(offset);
			return reach;
		}

		// The shapes of a symbol of `instance` into `occupied`, one entry per shape (groups without rules split into their
		// shapes): a shape without rules by its stroked outline (and its fill), one with rules by its reach (shapeReach());
		// false when one may go anywhere.
		bool addShapeReach(Occupancy& occupied, const SymbolShape& shape, const Instance& instance, const Theme& theme)
		{
			if (shape.type == SymbolShape::Type::Group && shape.rules.empty())
			{
				for (const SymbolShape& child : shape.shapes)
					if (!addShapeReach(occupied, child, instance, theme))
						return false;
				return true;
			}
			const int turns = quarterTurns(instance);
			const QTransform placement = orientationOf(turns, instance.mirrored) * QTransform::fromTranslate(instance.position.x(), instance.position.y());
			const bool outlined = shape.type == SymbolShape::Type::Line || shape.type == SymbolShape::Type::Polyline
				|| shape.type == SymbolShape::Type::Rect || shape.type == SymbolShape::Type::Circle || shape.type == SymbolShape::Type::Arc;
			if (shape.rules.empty() && outlined)
			{
				// As SymbolDrawer draws it: a round-capped, round-joined stroke, the fill of a closed shape.
				const QPainterPath outline = placement.map(shapeOutline(shape));
				if (outline.isEmpty())
					return true;
				QPainterPathStroker stroker;
				stroker.setWidth(shape.width > 0 ? shape.width : kLineWidth);
				stroker.setCapStyle(Qt::RoundCap);
				stroker.setJoinStyle(Qt::RoundJoin);
				QPainterPath region = stroker.createStroke(outline);
				const bool closed = shape.type == SymbolShape::Type::Rect || shape.type == SymbolShape::Type::Circle
					|| (shape.type == SymbolShape::Type::Polyline && shape.closed);
				if (closed && theme.token(shape.fill).isValid())
					region = region.united(outline);
				occupied.add(region.boundingRect(), 0, std::move(region));
				return true;
			}
			const Reach reach = shapeReach(shape, turns, instance.mirrored);
			if (reach.unbounded)
				return false;
			if (!reach.box.isNull())
				occupied.add(placement.mapRect(reach.box));
			return true;
		}

		// A block without a symbol of its own, drawn from its appearance (T-067): the symbol built once per paint.
		struct BlockLook
		{
			Symbol symbol;
			QImage image;
			QRectF imageArea;	// symbol coordinates
		};

		// Layer 2 (T-104), sizes in mm on the paper (sheetLayout() divides by gridMm).
		constexpr double kFrameLineMm = 0.5;		// frame and title block outline
		constexpr double kThinLineMm = 0.25;		// zone ticks and title block cells
		constexpr double kTickMm = 5.0;				// zone tick: from the frame outwards
		constexpr double kZoneLabelOffsetMm = 5.0;	// zone label centre: from the frame outwards (middle of the 10 mm margin)
		constexpr double kZoneLabelMm = 3.5;		// zone label height
		constexpr double kCaptionMm = 1.8;			// title block caption height
		constexpr double kCellInsetMm = 1.0;		// caption and value from the cell edges
		constexpr double kTitleBlockRefWidthMm = 180.0;	// the cell table's width (SheetFormatMm::kTitleBlockWidth)
		constexpr double kTitleBlockRefHeightMm = 40.0;

		// One cell of the ISO 7200-like title block: its rectangle in mm in the 180 x 40 mm block (scaled to the
		// block's actual width), the titleBlockFields() key it shows, its caption and the value's text height.
		struct TitleCell
		{
			double x;
			double y;
			double width;
			double height;
			const char* key;
			const char* caption;
			double valueMm;
			bool bold;
		};

		// Left: the parties and the plant; middle: the title, block and sheet name, the sheet's aspects; right: the
		// document identity and the sheet number.
		constexpr TitleCell kTitleCells[] = {
			{ 0, 0, 50, 10, "company", QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Company"), 2.5, false },
			{ 0, 10, 50, 10, "customer", QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Customer"), 2.5, false },
			{ 0, 20, 50, 10, "plant", QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Plant"), 2.5, false },
			{ 0, 30, 50, 10, "location", QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Location"), 2.5, false },
			{ 50, 0, 80, 20, "title", QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Title"), 5.0, true },
			{ 50, 20, 40, 10, "definition", QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Block"), 2.5, false },
			{ 90, 20, 40, 10, "sheetName", QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Sheet name"), 2.5, false },
			{ 50, 30, 40, 10, "sheetFunction", QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Function (=)"), 2.5, false },
			{ 90, 30, 40, 10, "sheetLocation", QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Mounting location (+)"), 2.5, false },
			{ 130, 0, 50, 10, "drawingNumber", QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Drawing number"), 2.5, true },
			{ 130, 10, 20, 10, "documentRevision", QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Revision"), 2.5, false },
			{ 150, 10, 30, 10, "date", QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Date"), 2.5, false },
			{ 130, 20, 25, 10, "author", QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Author"), 2.5, false },
			{ 155, 20, 25, 10, "checkedBy", QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Checked by"), 2.5, false },
			{ 130, 30, 50, 10, "sheet", QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Sheet"), 3.5, true },
		};

		// The rectangle of `cell` in grid units in the title block `block`.
		QRectF cellRect(const TitleCell& cell, const QRectF& block)
		{
			const double sx = block.width() / kTitleBlockRefWidthMm;
			const double sy = block.height() / kTitleBlockRefHeightMm;
			return QRectF(block.left() + cell.x * sx, block.top() + cell.y * sy, cell.width * sx, cell.height * sy);
		}

		QPen framePen(const QColor& colour, double width)
		{
			return QPen(colour, width, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin);
		}

		// The value texts of one title block, ready to draw: titleBlockFields() laid out into kTitleCells, elided to
		// their cells. Kept per block, sheet and block stamp; the project properties, the block's name, the language
		// and the layout are compared too, because they do not renew the stamp.
		struct TitleText
		{
			QPointF at;		// bottom-left, grid units
			QString text;
			double size = 0;	// grid units
			bool bold = false;
		};

		struct TitleEntry
		{
			QUuid block;
			Id sheet = 0;
			quint64 stamp = 0;
			ProjectProperties properties;
			LocalizedText name;
			QString language;
			QRectF titleBlock;
			double gridMm = 0;
			std::shared_ptr<const std::vector<TitleText>> texts;
		};
		constexpr std::size_t kTitleCacheSize = 8;	// as the junction dots: a few open sheets

		std::shared_ptr<const std::vector<TitleText>> titleTexts(const Project& project, const Definition& block, Id sheet,
																   const SheetLayout& layout, const QString& language, Fonts& fonts)
		{
			CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_3);
			const auto matches = [&](const TitleEntry& entry)
			{
				return entry.block == block.id() && entry.sheet == sheet && entry.stamp == block.stamp() && entry.gridMm == layout.gridMm
					&& entry.titleBlock == layout.titleBlock && entry.language == language && entry.name == block.name
					&& entry.properties == project.properties;
			};
			static std::mutex mutex;
			static std::vector<TitleEntry> cache;	// most recently used first
			const std::lock_guard<std::mutex> lock(mutex);
			const auto hit = std::find_if(cache.begin(), cache.end(), matches);
			if (hit != cache.end())
			{
				std::rotate(cache.begin(), hit, hit + 1);
				return cache.front().texts;
			}

			const std::map<QString, QString> fields = titleBlockFields(project, block.id(), sheet, language);
			const double mm = 1.0 / layout.gridMm;
			auto texts = std::make_shared<std::vector<TitleText>>();
			for (const TitleCell& cell : kTitleCells)
			{
				const auto field = fields.find(QLatin1String(cell.key));
				if (field == fields.end() || field->second.isEmpty())
					continue;
				const QRectF rect = cellRect(cell, layout.titleBlock);
				TitleText text;
				text.size = cell.valueMm * mm;
				text.bold = cell.bold;
				text.at = QPointF(rect.left() + kCellInsetMm * mm, rect.bottom() - kCellInsetMm * mm);
				// Elided in the pixels drawUprightText lays the text out in.
				const int pixels = std::max(1, int(std::lround(text.size / kPixel)));
				const QFontMetricsF metrics(fonts.get(pixels, text.bold ? QFont::Bold : QFont::Normal));
				text.text = metrics.elidedText(field->second, Qt::ElideRight, (rect.width() - 2 * kCellInsetMm * mm) / kPixel);
				texts->push_back(std::move(text));
			}
			cache.erase(std::remove_if(cache.begin(), cache.end(),
									   [&](const TitleEntry& entry) { return entry.block == block.id() && entry.sheet == sheet; }),
						cache.end());
			cache.insert(cache.begin(), TitleEntry{ block.id(), sheet, block.stamp(), project.properties, block.name, language, layout.titleBlock,
													layout.gridMm, texts });
			if (cache.size() > kTitleCacheSize)
				cache.pop_back();
			return texts;
		}
	}

	// A layer-6 text as drawUprightText() takes it; `key` names it for the StaticLayerCache (I-018), `live` when it may
	// show a signal value.
	struct SheetRenderer::LayerText
	{
		quint64 key = 0;
		QPointF at;
		QString text;
		TextAnchor anchor = TextAnchor::Left;
		double size = 0.0;
		QFont::Weight weight = QFont::Normal;
		QColor colour;
		double angle = 0.0;
		bool live = false;
	};

	namespace
	{
		// The symbol an instance is drawn with: its definition's, a block's appearance or a fan-out's (built once into
		// `generated`); nullptr for a stand-in box.
		const Symbol* drawnSymbol(const Project& project, const Definition* definition, const QString& standard,
								  const QString& language, const Theme& theme, std::map<QUuid, Symbol>& generated)
		{
			if (!definition)
				return nullptr;
			if (const Symbol* symbol = symbolOf(*definition, standard))
				return symbol;
			if (definition->kind() != Definition::Kind::Block && !isFanOut(*definition))
				return nullptr;
			auto found = generated.find(definition->id());
			if (found == generated.end())
			{
				const std::vector<PinDecl> pins = pinsOf(project, *definition);
				found = generated
							.emplace(definition->id(), definition->kind() == Definition::Kind::Block
														   ? blockSymbol(*definition, pins, blockSize(project, *definition), language)
														   : fanOutSymbol(pins, theme.busWidth))
							.first;
			}
			return &found->second;
		}
	}

	std::vector<SheetRenderer::LayerText> SheetRenderer::layerTexts(const QRectF& margin, const CrossReferenceLayout* references) const
	{
		CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_3);
		std::vector<LayerText> out;
		const Sheet* sheet = m_block.sheet(m_sheet);
		if (!sheet)
			return out;
		// The designation drawn for an instance's device ("-Q1", "=A1+S2-Q1"); empty without a device, tag or aspect.
		const QString noDesignation;
		const auto designationOf = [references, &noDesignation](Id instance) -> const QString& {
			if (!references)
				return noDesignation;
			const auto found = references->designations.find(instance);
			return found != references->designations.end() ? found->second : noDesignation;
		};

		// Stand-ins: the tag right of the box (or "unbound"), "?" on a placeholder, the bench's pin name left of it; in
		// that order over all stand-ins.
		struct Placed
		{
			const Instance* instance;
			const Definition* definition;
			const Symbol* symbol;
		};
		std::vector<Placed> placed;
		std::vector<LayerText> tags;
		std::vector<LayerText> unbound;
		std::vector<LayerText> unknown;
		std::vector<LayerText> pinNames;
		std::map<QUuid, Symbol> generated;
		for (const Instance& instance : sheet->instances())
		{
			const QRectF box = instanceBounds(m_project, instance, m_standard);
			if (!margin.intersects(box.adjusted(-1, -1, 1, 1)))
				continue;
			const Definition* definition = m_project.definition(instance.definition);
			if (const Symbol* symbol = drawnSymbol(m_project, definition, m_standard, m_language, m_theme, generated))
			{
				placed.push_back({ &instance, definition, symbol });
				continue;
			}
			const QPointF tagAt(box.right() + kTagGap, box.center().y());
			if (m_textsVisible && m_block.device(instance.device()))
			{
				if (const QString& designation = designationOf(instance.id()); !designation.isEmpty())
					tags.push_back({ textKey(instance.id(), kTagText), tagAt, designation, TextAnchor::Left, kLabelSize, QFont::DemiBold, m_theme.label });
			}
			else if (m_textsVisible && isUnboundFollower(m_project, instance))
				unbound.push_back({ textKey(instance.id(), kUnboundText), tagAt, unboundText(), TextAnchor::Left, kLabelSize, QFont::DemiBold, m_theme.warn });
			if (m_textsVisible && (!definition || definition->kind() == Definition::Kind::Unknown))
				unknown.push_back({ textKey(instance.id(), kUnknownText), box.center(), QStringLiteral("?"), TextAnchor::Center, kLabelSize, QFont::DemiBold,
									m_theme.warn });
			if (m_benchSymbols && definition)
				if (const std::vector<PinDecl> pins = pinsOf(m_project, *definition); !pins.empty())
					pinNames.push_back({ textKey(instance.id(), kPinNameText), QPointF(box.left() - kTagGap, box.top()), pins.front().name, TextAnchor::Right,
										 kTerminalSize, QFont::Normal, m_theme.label });
		}
		for (std::vector<LayerText>* part : { &tags, &unbound, &unknown, &pinNames })
			std::move(part->begin(), part->end(), std::back_inserter(out));

		// Symbols: text fields, the tag when no field shows it, terminal designations beside the leads; none below the
		// text zoom, like the stand-in tags (T-059: laid out at sub-pixel size they cost most of a zoomed-out frame).
		if (!m_textsVisible)
			return out;
		std::map<Id, std::map<PinRef, QString>> deviceTerminals;
		for (const Placed& part : placed)
		{
			const Instance& instance = *part.instance;
			const int turns = quarterTurns(instance);
			const QString& designation = designationOf(instance.id());
			const bool unboundContact = isUnboundFollower(m_project, instance);	// "unbound" in `warn` where the tag goes

			bool tagShown = false;
			for (std::size_t k = 0; k < part.symbol->texts.size(); ++k)
			{
				const SymbolText& field = part.symbol->texts[k];
				const bool tagField = field.text.contains(QLatin1String("{tag}"));
				tagShown = tagShown || tagField;
				QPointF offset;
				const auto placement = instance.texts.find(field.key);
				if (placement != instance.texts.end())
				{
					if (placement->second.hidden)
						continue;
					offset = placement->second.offset;
				}
				const bool markUnbound = unboundContact && tagField;
				LayerText text{ textKey(instance.id(), kFieldText + k),
								Geometry::toSheet(instance, field.position) + offset,
								markUnbound ? unboundText()
											: instanceText(m_project, m_block, instance, field.text, m_frame, m_blockPath, &designation).trimmed(),
								orientAnchor(field.anchor, turns, instance.mirrored),
								field.size > 0 ? field.size : kLabelSize,
								QFont::DemiBold,
								markUnbound ? m_theme.warn : m_theme.label };
				text.live = !markUnbound && liveTemplate(m_project, m_block, instance, part.definition, field.text);
				out.push_back(std::move(text));
			}
			if (!tagShown && (!designation.isEmpty() || unboundContact))
				out.push_back({ textKey(instance.id(), kSymbolTagText), Geometry::toSheet(instance, QPointF(part.symbol->bounds.right() + kTagGap, 0)),
								unboundContact ? unboundText() : designation, orientAnchor(TextAnchor::Left, turns, instance.mirrored), kLabelSize,
								QFont::DemiBold, unboundContact ? m_theme.warn : m_theme.label });

			// Terminal designations (web app drawComp()): along the lead from the pin, beside it to the left or above,
			// aligned away from the lead.
			const std::vector<PinDecl> pins = pinsOf(m_project, *part.definition);
			for (std::size_t k = 0; k < pins.size(); ++k)
			{
				const PinDecl& pin = pins[k];
				QString name;
				if (instance.device() != 0)
				{
					auto terminals = deviceTerminals.find(instance.device());
					if (terminals == deviceTerminals.end())
						terminals = deviceTerminals.emplace(instance.device(), m_block.terminals(m_project, instance.device())).first;
					const auto it = terminals->second.find({ instance.id(), pin.id() });
					if (it != terminals->second.end())
						name = it->second;
				}
				else
					name = m_block.terminal(m_project, { instance.id(), pin.id() });
				if (name.isEmpty())
					continue;
				const QPointF at(pin.position);
				const QPointF along = leadDirection(*part.symbol, at);
				const QPointF aside(-std::abs(along.y()), -std::abs(along.x()));
				const double side = (Geometry::toSheet(instance, aside) - QPointF(instance.position)).x();
				const TextAnchor anchor = side < -0.3 ? TextAnchor::Right : side > 0.3 ? TextAnchor::Left : TextAnchor::Center;
				out.push_back({ textKey(instance.id(), kTerminalText + k), Geometry::toSheet(instance, at + along * kTerminalAlong + aside * kTerminalAside),
								name, anchor, kTerminalSize, QFont::Normal, m_theme.label });
			}
		}
		return out;
	}

	std::shared_ptr<const Occupancy> SheetRenderer::occupancy() const
	{
		CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_2);
		auto occupied = std::make_shared<Occupancy>();
		const Sheet* sheet = m_block.sheet(m_sheet);
		if (!sheet)
			return occupied;
		const auto grown = [](const QRectF& box, double by) { return box.adjusted(-by, -by, by, by); };

		// Stage 0, wherever it is (a symbol off the view may turn into it): selection backdrops and link lines, wires
		// (a selected one wider), junction dots, symbols, block images and stand-ins.
		const auto selected = [this](Id id) { return std::find(m_selection.begin(), m_selection.end(), id) != m_selection.end(); };
		for (const Instance& instance : sheet->instances())
			if (selected(instance.id()))
				occupied->add(backdropOf(instanceBounds(m_project, instance, m_standard)));
		for (const Label& label : sheet->labels())
			if (selected(label.id()))
				occupied->add(backdropOf(labelBounds(label)));
		for (const Graphic& graphic : sheet->graphics())
			if (selected(graphic.id()))
				occupied->add(backdropOf(graphicBounds(graphic)));
		if (m_selection.size() == 1)
			if (const Instance* source = m_block.instance(m_selection.front()))
				for (Id id : linkedInstances(m_project, m_block, source->id()))
					for (const Instance& linked : sheet->instances())
						if (linked.id() == id)
						{
							occupied->add(backdropOf(instanceBounds(m_project, linked, m_standard)));
							occupied->add(grown(QRectF(QPointF(source->position), QPointF(linked.position)).normalized(), kLinkWidth / 2));
						}
		const std::shared_ptr<const BusNets> buses = busNets(m_project, m_block);
		for (const Wire& wire : sheet->wires())
		{
			const bool bus = buses->isBusWire(wire.id());
			const double width = selected(wire.id()) ? (bus ? m_theme.busWidth + kSelectedWire - kLineWidth : kSelectedWire) : bus ? m_theme.busWidth : kLineWidth;
			const double half = std::max(width, bus ? m_theme.busWidth : kLineWidth) / 2;
			for (std::size_t i = 1; i < wire.points.size(); ++i)
				occupied->add(grown(QRectF(QPointF(wire.points[i - 1]), QPointF(wire.points[i])).normalized(), half));
		}
		const double dotRadius = std::max(kJunctionRadius, m_theme.busWidth);
		for (const QPoint& dot : *junctionDots(m_project, m_block, m_sheet))
			occupied->add(QRectF(QPointF(dot) - QPointF(dotRadius, dotRadius), QSizeF(2 * dotRadius, 2 * dotRadius)));
		std::map<QUuid, Symbol> generated;
		for (const Instance& instance : sheet->instances())
		{
			const Definition* definition = m_project.definition(instance.definition);
			const std::vector<PinDecl> pins = definition ? pinsOf(m_project, *definition) : std::vector<PinDecl>();
			if (const Symbol* symbol = drawnSymbol(m_project, definition, m_standard, m_language, m_theme, generated))
			{
				for (const SymbolShape& shape : symbol->shapes)
					if (!addShapeReach(*occupied, shape, instance, m_theme))
					{
						occupied->addEverywhere();	// a shape that may go anywhere: nothing is baked
						return occupied;
					}
				if (definition->kind() == Definition::Kind::Block && !symbolOf(*definition, m_standard))
				{
					const QRectF area = blockImageArea(pins, blockSize(m_project, *definition));
					occupied->add(QRectF(Geometry::toSheet(instance, area.topLeft()), Geometry::toSheet(instance, area.bottomRight())).normalized());
				}
				continue;
			}
			// A stand-in: the box, its strokes and the leads to the pins.
			QRectF box = instanceBounds(m_project, instance, m_standard);
			for (const PinDecl& pin : pins)
				box |= QRectF(QPointF(instance.pinPosition(pin)), QSizeF(0, 0));
			occupied->add(grown(box, kLineWidth / 2));
		}

		// Stage 1: labels (their texts too) and the contact mirrors, drawn between the layer-6 and the cross-reference
		// texts.
		for (const Label& label : sheet->labels())
		{
			const LabelLook look = labelLook(label);
			occupied->add(grown(look.bounds | labelBounds(label), kLineWidth), 1);
			occupied->add(uprightTextBox(look.textAt, look.text, look.anchor, kLabelTextSize, kLabelWeight, look.angle), 1);
		}
		if (const std::shared_ptr<const CrossReferenceLayout> references = crossReferenceLayout(m_project, m_block, m_sheet, m_standard))
			for (const ContactMirrorLook& mirror : references->mirrors)
			{
				for (const QLineF& line : mirror.lines)
					occupied->add(grown(QRectF(line.p1(), line.p2()).normalized(), kPixel / 2), 1);
				for (const auto& glyph : mirror.glyphs)
					occupied->add(grown(glyph.first, kPixel), 1);
			}
		return occupied;
	}

	void SheetRenderer::bakeTexts(QPainter& painter, const QRectF& visible, const Occupancy& occupied, std::unordered_set<quint64>& baked) const
	{
		CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_2);
		baked.clear();
		// Text boxes are measured with the fonts only in a GUI application; a plain, uniform scale is what the reach in
		// device pixels assumes.
		const QTransform device = painter.deviceTransform();
		if (!m_block.sheet(m_sheet) || !qobject_cast<QGuiApplication*>(QCoreApplication::instance()) || device.type() > QTransform::TxScale
			|| device.m11() != device.m22() || device.m11() <= 0)
			return;
		// Antialiasing: a device pixel around a text and around what it must not touch.
		const double reach = 2.0 / device.m11();
		const QRectF margin = visible.adjusted(-1, -1, 1, 1);

		painter.save();
		painter.setRenderHint(QPainter::Antialiasing);
		const QTransform base = painter.worldTransform();
		Fonts fonts;
		// A text is baked when it is fixed and free; one that is not is drawn later, so it occupies its box for the texts
		// after it.
		Occupancy later;
		const auto bake = [&](quint64 key, const QPointF& at, const QString& text, TextAnchor anchor, double size, QFont::Weight weight,
							  const QColor& colour, double angle, bool live, int stage)
		{
			const QRectF box = uprightTextBox(at, text, anchor, size, weight, angle);
			const QRectF test = box.adjusted(-reach, -reach, reach, reach);
			if (live || occupied.hits(test, stage) || later.hits(test))
			{
				later.add(box);
				return;
			}
			drawUprightText(painter, fonts, base, at, text, anchor, size, weight, colour, angle);
			baked.insert(key);
		};
		const std::shared_ptr<const CrossReferenceLayout> references =
			m_textsVisible ? crossReferenceLayout(m_project, m_block, m_sheet, m_standard) : nullptr;
		for (const LayerText& text : layerTexts(margin, references.get()))
			bake(text.key, text.at, text.text, text.anchor, text.size, text.weight, text.colour, text.angle, text.live, 0);
		if (references)
			for (std::size_t i = 0; i < references->texts.size(); ++i)
				if (const CrossReferenceText& text = references->texts[i]; margin.intersects(text.box))
					bake(referenceTextKey(i), text.at, text.text, text.anchor, kCrossReferenceTextSize, QFont::Normal, m_theme.label, 0.0, false, 1);
		painter.restore();
	}

	void SheetRenderer::paintPage(QPainter& painter, const QRectF& visible, const SheetLayout& layout) const
	{
		CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_2);
		if (!visible.intersects(layout.paper))
			return;
		const double mm = 1.0 / layout.gridMm;	// grid units per mm
		const QRectF& frame = layout.frame;
		const QRectF& block = layout.titleBlock;
		const QRectF margin = visible.adjusted(-1, -1, 1, 1);	// pens reach past the geometry

		// Zone ticks at the inner zone borders, from the frame outwards.
		QVector<QLineF> ticks;
		ticks.reserve(2 * (kZoneColumns - 1 + kZoneRows - 1));
		for (int column = 2; column <= kZoneColumns; ++column)
		{
			const double x = zoneRect(layout, column, 0).left();
			ticks.append(QLineF(x, frame.top(), x, frame.top() - kTickMm * mm));
			ticks.append(QLineF(x, frame.bottom(), x, frame.bottom() + kTickMm * mm));
		}
		for (int row = 1; row < kZoneRows; ++row)
		{
			const double y = zoneRect(layout, 1, row).top();
			ticks.append(QLineF(frame.left(), y, frame.left() - kTickMm * mm, y));
			ticks.append(QLineF(frame.right(), y, frame.right() + kTickMm * mm, y));
		}
		painter.setBrush(Qt::NoBrush);
		painter.setPen(framePen(m_theme.ink, kThinLineMm * mm));
		painter.drawLines(ticks);

		// The title block on the paper colour (no grid dots behind its texts), its cells thin, its outline and the
		// frame thick.
		const bool blockVisible = margin.intersects(block);
		if (blockVisible)
		{
			painter.fillRect(block, m_theme.bg);
			for (const TitleCell& cell : kTitleCells)
				painter.drawRect(cellRect(cell, block));
		}
		painter.setPen(framePen(m_theme.ink, kFrameLineMm * mm));
		painter.drawRect(frame);
		if (blockVisible)
			painter.drawRect(block);

		if (!m_textsVisible)
			return;
		const QTransform base = painter.worldTransform();
		Fonts fonts;
		// Zone labels: column numbers above and below the frame, row letters left and right of it.
		const double offset = kZoneLabelOffsetMm * mm;
		const double labelSize = kZoneLabelMm * mm;
		const auto label = [&](const QPointF& at, const QString& text)
		{
			if (margin.contains(at))
				drawUprightText(painter, fonts, base, at, text, TextAnchor::Center, labelSize, QFont::Normal, m_theme.ink);
		};
		for (int column = 1; column <= kZoneColumns; ++column)
		{
			const QString text = QString::number(column);
			const double x = zoneRect(layout, column, 0).center().x();
			label(QPointF(x, frame.top() - offset), text);
			label(QPointF(x, frame.bottom() + offset), text);
		}
		for (int row = 0; row < kZoneRows; ++row)
		{
			Zone zone;
			zone.row = row;
			const QString text(zone.rowLetter());
			const double y = zoneRect(layout, 1, row).center().y();
			label(QPointF(frame.left() - offset, y), text);
			label(QPointF(frame.right() + offset, y), text);
		}

		if (!blockVisible)
			return;
		// Captions top-left in each cell, values bottom-left.
		const double inset = kCellInsetMm * mm;
		for (const TitleCell& cell : kTitleCells)
		{
			const QRectF rect = cellRect(cell, block);
			drawUprightText(painter, fonts, base, rect.topLeft() + QPointF(inset, inset * 0.6),
							QCoreApplication::translate("CircuitSimulator::SheetRenderer", cell.caption), TextAnchor::TopLeft, kCaptionMm * mm,
							QFont::Normal, m_theme.label);
		}
		for (const TitleText& text : *titleTexts(m_project, m_block, m_sheet, layout, m_language, fonts))
			drawUprightText(painter, fonts, base, text.at, text.text, TextAnchor::BottomLeft, text.size, text.bold ? QFont::Bold : QFont::Normal,
							m_theme.ink);
	}

	double SheetRenderer::wireWidth(Id wire) const
	{
		return busNets(m_project, m_block)->isBusWire(wire) ? m_theme.busWidth : kLineWidth;
	}

	QString defaultLanguage()
	{
		return QLocale().language() == QLocale::German ? QStringLiteral("de") : QStringLiteral("en");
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
		paintStatic(painter, visible);
		paintDynamic(painter, visible);
	}

	void SheetRenderer::paintStatic(QPainter& painter, const QRectF& visible) const
	{
		CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		painter.save();
		painter.setRenderHint(QPainter::Antialiasing);

		// Layer 1: paper and grid, every 5th dot stronger.
		CS_RENDER_PROFILING_NONSCOPED_BLOCK("paper and grid", CS_COLOR_STAGE_2);
		// Page mode: the paper of a sheet with a format on the desk, the grid only where a whole dot fits on the paper.
		const Sheet* shown = m_pageMode ? m_block.sheet(m_sheet) : nullptr;
		const SheetLayout layout = shown ? sheetLayout(shown->format, m_project.settings.gridMm) : SheetLayout();
		bool gridShown = m_theme.showGrid && m_gridVisible;
		int x0 = int(std::floor(visible.left()));
		int x1 = int(std::ceil(visible.right()));
		int y0 = int(std::floor(visible.top()));
		int y1 = int(std::ceil(visible.bottom()));
		if (layout.hasPaper())
		{
			painter.fillRect(visible, m_theme.desk);
			const QRectF paper = visible.intersected(layout.paper);
			gridShown = gridShown && !paper.isEmpty();
			if (!paper.isEmpty())
				painter.fillRect(paper, m_theme.bg);
			const QRectF dotArea = layout.paper.adjusted(kGridDotMajor / 2, kGridDotMajor / 2, -kGridDotMajor / 2, -kGridDotMajor / 2);
			x0 = std::max(x0, int(std::ceil(dotArea.left())));
			x1 = std::min(x1, int(std::floor(dotArea.right())));
			y0 = std::max(y0, int(std::ceil(dotArea.top())));
			y1 = std::min(y1, int(std::floor(dotArea.bottom())));
		}
		else
			painter.fillRect(visible, m_theme.bg);
		if (gridShown)
		{
			for (int x = x0; x <= x1; ++x)
				for (int y = y0; y <= y1; ++y)
				{
					const double size = x % 5 == 0 && y % 5 == 0 ? kGridDotMajor : kGridDot;
					painter.fillRect(QRectF(x - size / 2, y - size / 2, size, size), m_theme.grid);
				}
		}
		CS_RENDER_PROFILING_END_BLOCK;

		// Layer 2: frame, zones and title block (T-104).
		if (layout.hasPaper())
			paintPage(painter, visible, layout);

		// Layer 3: sheet graphics (T-109) in list order, with the symbol shape code: no rules evaluated (no animation),
		// images from the block's resources, text shapes only above the text zoom.
		const Sheet* sheet = m_block.sheet(m_sheet);
		if (sheet && !sheet->graphics().empty())
		{
			CS_RENDER_PROFILING_BLOCK("graphics", CS_COLOR_STAGE_2);
			const QRectF margin = visible.adjusted(-1, -1, 1, 1);	// pens reach past the geometry
			Fonts fonts;
			SymbolContext context;
			context.theme = &m_theme;
			context.fonts = &fonts;
			context.base = painter.worldTransform();
			context.resources = &m_block.resources;
			context.texts = m_textsVisible;
			for (const Graphic& graphic : sheet->graphics())
				if (margin.intersects(graphicBounds(graphic).adjusted(-0.001, -0.001, 0.001, 0.001)))
					drawShape(painter, graphic.shape, context);
		}
		painter.restore();
	}

	void SheetRenderer::paintDynamic(QPainter& painter, const QRectF& visible) const
	{
		paintDynamic(painter, visible, nullptr);
	}

	void SheetRenderer::paintDynamic(QPainter& painter, const QRectF& visible, const std::unordered_set<quint64>* baked) const
	{
		CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		const Sheet* sheet = m_block.sheet(m_sheet);
		if (!sheet)
			return;
		painter.save();
		painter.setRenderHint(QPainter::Antialiasing);
		const Potentials potentials(m_theme, m_frame, m_blockPath, m_sheet);
		const QRectF margin = visible.adjusted(-1, -1, 1, 1);	// leads, dots and pens reach past the geometry
		const QTransform base = painter.worldTransform();
		Fonts fonts;

		// Selection backdrops behind wires and symbols: the box grown by 4 px across and 2 px along, rounded; labels and
		// graphics get theirs around their boxes (T-109).
		const auto selected = [this](Id id) { return std::find(m_selection.begin(), m_selection.end(), id) != m_selection.end(); };
		if (!m_selection.empty())
		{
			QColor backdrop = m_theme.sel;
			backdrop.setAlpha(kBackdropAlpha);
			painter.setPen(Qt::NoPen);
			painter.setBrush(backdrop);
			for (const Instance& instance : sheet->instances())
				if (selected(instance.id()))
					painter.drawRoundedRect(backdropOf(instanceBounds(m_project, instance, m_standard)), 8 * kPixel, 8 * kPixel);
			for (const Label& label : sheet->labels())
				if (selected(label.id()))
					painter.drawRoundedRect(backdropOf(labelBounds(label)), 8 * kPixel, 8 * kPixel);
			for (const Graphic& graphic : sheet->graphics())
				if (selected(graphic.id()))
					painter.drawRoundedRect(backdropOf(graphicBounds(graphic)), 8 * kPixel, 8 * kPixel);
			painter.setBrush(Qt::NoBrush);
		}
		// One selected coil or contact (T-043): its linked parts on this sheet get a backdrop in `hl` and a dashed line
		// from its origin (web app linked()).
		if (m_selection.size() == 1)
			if (const Instance* source = m_block.instance(m_selection.front()))
			{
				QColor backdrop = m_theme.hl;
				backdrop.setAlpha(kBackdropAlpha);
				QPen link(m_theme.hl, kLinkWidth);
				link.setDashPattern({ 6 * kPixel / kLinkWidth, 5 * kPixel / kLinkWidth });
				for (Id id : linkedInstances(m_project, m_block, source->id()))
				{
					const auto found = std::find_if(sheet->instances().begin(), sheet->instances().end(),
													[id](const Instance& instance) { return instance.id() == id; });
					if (found == sheet->instances().end())
						continue;	// on another sheet
					const Instance* linked = &*found;
					painter.setPen(Qt::NoPen);
					painter.setBrush(backdrop);
					painter.drawRoundedRect(backdropOf(instanceBounds(m_project, *linked, m_standard)), 8 * kPixel, 8 * kPixel);
					painter.setBrush(Qt::NoBrush);
					painter.setPen(link);
					painter.drawLine(QPointF(source->position), QPointF(linked->position));
				}
			}

		// Layer 4: wires, coloured by the potential of their first point, a bus net's thick (T-081), and junction dots.
		CS_RENDER_PROFILING_NONSCOPED_BLOCK("wires", CS_COLOR_STAGE_2);
		const std::shared_ptr<const BusNets> buses = busNets(m_project, m_block);
		std::vector<const Wire*> busWiresInView;	// in view; their junction dots are drawn scaled to the bus width
		for (const Wire& wire : sheet->wires())
		{
			if (wire.points.size() < 2 || !margin.intersects(boundsOf(wire.points).adjusted(0, 0, 0.001, 0.001)))
				continue;
			QPolygonF line;
			for (const QPoint& p : wire.points)
				line << QPointF(p);
			const bool bus = buses->isBusWire(wire.id());
			if (bus)
				busWiresInView.push_back(&wire);
			stroked(painter, potentials.at(wire.points.front()), m_theme, [&painter, &line]() { painter.drawPolyline(line); },
					bus ? m_theme.busWidth : kLineWidth);
			if (selected(wire.id()))
			{
				painter.setPen(QPen(m_theme.sel, bus ? m_theme.busWidth + kSelectedWire - kLineWidth : kSelectedWire, Qt::SolidLine, Qt::RoundCap,
									Qt::RoundJoin));
				painter.drawPolyline(line);
			}
		}
		CS_RENDER_PROFILING_END_BLOCK;

		// Junction dots, cached per sheet edit; only those in view (the dots are sorted by x). A dot on a bus wire
		// (T-097) is scaled to the bus: its radius is the theme's busWidth (twice the bus line across; the plain dot's
		// 4 px when that is larger), so it still stands out on the thick line.
		CS_RENDER_PROFILING_NONSCOPED_BLOCK("junction dots", CS_COLOR_STAGE_2);
		const std::shared_ptr<const std::vector<QPoint>> dots = junctionDots(m_project, m_block, m_sheet);
		const auto onBus = [&busWiresInView](const QPoint& dot) {
			for (const Wire* wire : busWiresInView)
				for (std::size_t i = 1; i < wire->points.size(); ++i)
				{
					const QPoint a = wire->points[i - 1];
					const QPoint b = wire->points[i];
					const qint64 cross = qint64(b.x() - a.x()) * (dot.y() - a.y()) - qint64(b.y() - a.y()) * (dot.x() - a.x());
					if (cross == 0 && dot.x() >= std::min(a.x(), b.x()) && dot.x() <= std::max(a.x(), b.x()) && dot.y() >= std::min(a.y(), b.y())
						&& dot.y() <= std::max(a.y(), b.y()))
						return true;
				}
			return false;
		};
		const double busRadius = std::max(kJunctionRadius, m_theme.busWidth);
		painter.setPen(Qt::NoPen);
		const auto first = std::lower_bound(dots->begin(), dots->end(), margin.left(),
											[](const QPoint& dot, double left) { return dot.x() < left; });
		for (auto it = first; it != dots->end() && it->x() <= margin.right(); ++it)
		{
			const QPointF centre(*it);
			if (!margin.contains(centre))
				continue;
			const Stroke style = potentials.at(*it);
			QColor colour = style.colour;
			if (style.alpha < 1.0)
				colour.setAlphaF(float(colour.alphaF() * style.alpha));
			painter.setBrush(colour);
			const double radius = busWiresInView.empty() || !onBus(*it) ? kJunctionRadius : busRadius;
			painter.drawEllipse(centre, radius, radius);
		}
		painter.setBrush(Qt::NoBrush);
		CS_RENDER_PROFILING_END_BLOCK;

		// Without animation state of the view, a frame is drawn in its settled state.
		std::unique_ptr<AnimationState> settled;
		const AnimationState* animation = m_animation;
		if (m_frame && !animation)
		{
			CS_RENDER_PROFILING_BLOCK("settled animation", CS_COLOR_STAGE_2);
			settled = std::make_unique<AnimationState>();
			settled->setPaused(true);
			settled->update(m_project, m_block, m_blockPath, *m_frame, m_standard);
			animation = settled.get();
		}

		// Layer 7 input gathered with the symbols: the parts with an active runtime condition, the leads carrying current.
		const RuntimeModel* model = m_frame ? m_frame->model.get() : nullptr;
		const ElectricalSolution* electrical = m_frame ? m_frame->electrical.get() : nullptr;
		const bool flowing = m_flowVisible && model && electrical;
		std::set<Id> warned;
		if (m_frame)
			for (const Diagnostic& diagnostic : m_frame->active)
				for (const Diagnostic::Location& location : diagnostic.locations)
					if (location.definition == m_block.id() && location.instancePath == m_blockPath)
						warned.insert(location.element);
		std::vector<QRectF> warnings;
		std::vector<FlowPiece> flow;
		// The current into each pin of `instance` (nullptr when it has no component in the solution).
		const auto pinCurrents = [&](const Instance& instance) -> const std::vector<NetworkSolver::Value>*
		{
			InstancePath path = m_blockPath;
			path.push_back(instance.id());
			const int component = model->component(path);
			if (component < 0 || std::size_t(component) >= electrical->pinCurrents.size())
				return nullptr;
			return &electrical->pinCurrents[std::size_t(component)];
		};

		// Cross-reference texts and designations (T-111), laid out once per content (crossReferenceLayout()); none below
		// the text zoom.
		const std::shared_ptr<const CrossReferenceLayout> references =
			m_textsVisible ? crossReferenceLayout(m_project, m_block, m_sheet, m_standard) : nullptr;
		// Layer 5: symbols; blocks without one from their appearance; parts without one as a stand-in box from the pin
		// extents with a lead to every pin.
		CS_RENDER_PROFILING_NONSCOPED_BLOCK("symbols", CS_COLOR_STAGE_2);
		std::map<QUuid, BlockLook> blockLooks;
		std::map<QUuid, Symbol> fanOutLooks;	// fan-outs without a symbol of their own (T-081)
		for (const Instance& instance : sheet->instances())
		{
			const Definition* definition = m_project.definition(instance.definition);
			const Symbol* symbol = definition ? symbolOf(*definition, m_standard) : nullptr;
			const QRectF box = instanceBounds(m_project, instance, m_standard);
			if (!margin.intersects(box.adjusted(-1, -1, 1, 1)))
				continue;
			const std::vector<PinDecl> pins = definition ? pinsOf(m_project, *definition) : std::vector<PinDecl>();
			const BlockLook* look = nullptr;
			if (!symbol && definition && definition->kind() == Definition::Kind::Block)
			{
				auto found = blockLooks.find(definition->id());
				if (found == blockLooks.end())
				{
					const QSize size = blockSize(m_project, *definition);
					found = blockLooks
								.emplace(definition->id(), BlockLook{ blockSymbol(*definition, pins, size, m_language), blockImage(*definition),
																	   blockImageArea(pins, size) })
								.first;
				}
				look = &found->second;
				symbol = &look->symbol;
			}
			else if (!symbol && definition && isFanOut(*definition))
			{
				auto found = fanOutLooks.find(definition->id());
				if (found == fanOutLooks.end())
					found = fanOutLooks.emplace(definition->id(), fanOutSymbol(pins, m_theme.busWidth)).first;
				symbol = &found->second;
			}
			if (warned.count(instance.id()) != 0)
				warnings.push_back(box);
			const std::vector<NetworkSolver::Value>* currents = flowing && definition ? pinCurrents(instance) : nullptr;

			if (symbol)
			{
				SymbolContext context;
				context.theme = &m_theme;
				context.fonts = &fonts;
				context.base = base;
				context.quarterTurns = quarterTurns(instance);
				context.mirrored = instance.mirrored;
				context.animation = animation;
				context.path = &m_blockPath;
				context.instance = instance.id();
				context.resources = definition ? &definition->resources : nullptr;
				if (m_frame)
					for (const PinDecl& pin : pins)
						context.leads.emplace_back(QPointF(pin.position), potentials.at(instance.pinPosition(pin)));
				painter.save();
				painter.translate(QPointF(instance.position));
				painter.rotate(90.0 * context.quarterTurns);
				if (instance.mirrored)
					painter.scale(-1, 1);
				drawSymbol(painter, *symbol, context);
				painter.restore();
				if (look && !look->image.isNull())
				{
					const QRectF& area = look->imageArea;
					drawImageFitted(painter, look->image,
									QRectF(Geometry::toSheet(instance, area.topLeft()), Geometry::toSheet(instance, area.bottomRight())).normalized());
				}
				// Current flows along each lead, into the part.
				if (currents)
					for (std::size_t k = 0; k < pins.size() && k < currents->size(); ++k)
					{
						const PinDecl& pin = pins[k];
						const QPointF start(instance.pinPosition(pin));
						const QPointF end = Geometry::toSheet(instance, leadEnd(*symbol, QPointF(pin.position)));
						if (carries((*currents)[k]) && end != start)
							flow.push_back({ start, end, (*currents)[k] });
					}
				continue;
			}

			for (std::size_t k = 0; k < pins.size(); ++k)
			{
				const QPoint position = instance.pinPosition(pins[k]);
				const QPointF end(std::clamp<double>(position.x(), box.left(), box.right()),
								  std::clamp<double>(position.y(), box.top(), box.bottom()));
				if (end == QPointF(position))
					continue;
				stroked(painter, potentials.at(position), m_theme,
						[&painter, &position, &end]() { painter.drawLine(QPointF(position), end); });
				if (currents && k < currents->size() && carries((*currents)[k]))
					flow.push_back({ QPointF(position), end, (*currents)[k] });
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
			// A missing definition or one of an unknown kind (T-061) shows as a dashed placeholder marked "?".
			const bool placeholder = !definition || definition->kind() == Definition::Kind::Unknown;
			QPen outline = linePen(placeholder ? m_theme.warn : m_theme.ink);
			if (placeholder)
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
			}
		}
		painter.setBrush(Qt::NoBrush);
		CS_RENDER_PROFILING_END_BLOCK;

		// Layer 6: texts, upright (layerTexts()): stand-in tags, symbol text fields, tags and terminal designations; those
		// a StaticLayerCache has in its image already (`baked`, I-018) are left out.
		CS_RENDER_PROFILING_NONSCOPED_BLOCK("texts", CS_COLOR_STAGE_2);
		for (const LayerText& text : layerTexts(margin, references.get()))
			if (!baked || baked->count(text.key) == 0)
				drawUprightText(painter, fonts, base, text.at, text.text, text.anchor, text.size, text.weight, text.colour, text.angle);

		// Labels (T-109), per kind (labelLook()): the line, flag or bar in the net's stroke (ink in edit mode), a page
		// reference's flag on the paper colour with its arrow tip filled in the net's colour (I-017); an unknown kind
		// dashed in `warn`. Texts only above the text zoom.
		for (const Label& label : sheet->labels())
		{
			const double reach = labelReach(label);
			if (!margin.adjusted(-reach, -reach, reach, reach).contains(QPointF(label.position)))
				continue;
			const LabelLook look = labelLook(label);
			const bool known = label.kind != Label::Kind::Unknown;
			if (!margin.intersects(look.bounds))
				continue;
			if (known)
			{
				if (look.closed)
				{
					painter.setPen(Qt::NoPen);
					painter.setBrush(m_theme.bg);
					painter.drawPolygon(look.line);
					painter.setBrush(Qt::NoBrush);
				}
				if (!look.arrow.isEmpty())
				{
					// The arrow tip, filled in the net's colour (the PE dashes stay on the lines).
					const Stroke style = potentials.at(label.position);
					QColor colour = style.colour;
					if (style.alpha < 1.0)
						colour.setAlphaF(float(colour.alphaF() * style.alpha));
					painter.setPen(Qt::NoPen);
					painter.setBrush(colour);
					painter.drawPolygon(look.arrow);
					painter.setBrush(Qt::NoBrush);
				}
				stroked(painter, potentials.at(label.position), m_theme, [&painter, &look]() {
					if (look.closed)
						painter.drawPolygon(look.line);
					else
						painter.drawPolyline(look.line);
					if (!look.bar.isNull())
						painter.drawLine(look.bar);
				});
			}
			else
			{
				QPen dashed = linePen(m_theme.warn, kPixel);
				dashed.setStyle(Qt::DashLine);
				painter.setPen(dashed);
				painter.drawPolygon(look.line);
			}
			if (m_textsVisible)
				drawUprightText(painter, fonts, base, look.textAt, look.text, look.anchor, kLabelTextSize, kLabelWeight, known ? m_theme.label : m_theme.warn,
								look.angle);
		}

		// Cross-references (T-111): the contact mirror under each driver (heads with contact glyphs, lines, rows
		// "1.5 13-14"), "/1.3" beside each follower, the partners "/2.1" beyond each page reference.
		if (references)
		{
			CS_RENDER_PROFILING_BLOCK("cross-references", CS_COLOR_STAGE_3);
			painter.setPen(linePen(m_theme.label, kPixel));
			for (const ContactMirrorLook& mirror : references->mirrors)
			{
				if (!margin.intersects(mirror.bounds))
					continue;
				for (const QLineF& line : mirror.lines)
					painter.drawLine(line);
				for (const auto& [box, kind] : mirror.glyphs)
					drawContactGlyph(painter, box, kind);
			}
			for (std::size_t i = 0; i < references->texts.size(); ++i)
				if (const CrossReferenceText& text = references->texts[i];
					margin.intersects(text.box) && (!baked || baked->count(referenceTextKey(i)) == 0))
					drawUprightText(painter, fonts, base, text.at, text.text, text.anchor, kCrossReferenceTextSize, QFont::Normal, m_theme.label);
		}
		CS_RENDER_PROFILING_END_BLOCK;

		// Layer 7: over-current marks, current flow, warning signs.
		CS_RENDER_PROFILING_NONSCOPED_BLOCK("overlays", CS_COLOR_STAGE_2);
		if (model && (flowing || !m_frame->overCurrentSegments.empty()))
		{
			std::unordered_set<Id> wires;	// the wires of this sheet
			for (const Wire& wire : sheet->wires())
				wires.insert(wire.id());
			// A bus wire carries one current per member along the same line (T-080): no flow dots on it, they would
			// lie on top of each other; the members show theirs past the fan-out. An over-current of any member marks
			// the bus segment.
			std::unordered_set<Id> busWires;
			for (const RuntimeModel::WireSegment& segment : model->segments)
				if (segment.member != 0 && segment.block == m_blockPath && wires.count(segment.wire) != 0)
					busWires.insert(segment.wire);
			const auto onSheet = [&](const RuntimeModel::WireSegment& segment)
			{
				return wires.count(segment.wire) != 0 && segment.block == m_blockPath
					&& margin.intersects(QRectF(QPointF(segment.from), QPointF(segment.to)).normalized().adjusted(0, 0, 0.001, 0.001));
			};

			QColor mark = m_theme.warn;
			mark.setAlphaF(float(kOverCurrentAlpha));
			painter.setPen(linePen(mark, kOverCurrentWidth));
			for (const int index : m_frame->overCurrentSegments)
				if (index >= 0 && std::size_t(index) < model->segments.size() && onSheet(model->segments[std::size_t(index)]))
				{
					const RuntimeModel::WireSegment& segment = model->segments[std::size_t(index)];
					painter.drawLine(QPointF(segment.from), QPointF(segment.to));
				}

			if (flowing)
			{
				for (std::size_t i = 0; i < model->segments.size() && i < electrical->currents.size(); ++i)
					if (carries(electrical->currents[i]) && onSheet(model->segments[i]) && busWires.count(model->segments[i].wire) == 0)
						flow.push_back({ QPointF(model->segments[i].from), QPointF(model->segments[i].to), electrical->currents[i] });
				std::vector<QPointF> flowDots;
				for (const FlowPiece& piece : flow)
				{
					const QPointF along = piece.to - piece.from;
					const double length = std::hypot(along.x(), along.y());
					for (double at = flowOffset(piece.current, m_frame->time); at < length; at += Overlay::kFlowGap)
					{
						const QPointF dot = piece.from + along * (at / length);
						if (margin.contains(dot))
							flowDots.push_back(dot);
					}
				}
				QPen pen(m_theme.flow, 2 * Overlay::kFlowRadius);
				pen.setCapStyle(Qt::RoundCap);
				CS_RENDER_PROFILING_BLOCK("flow dots draw", CS_COLOR_STAGE_3);
				if (!drawFlowDotStamps(painter, pen, flowDots))
				{
					painter.setPen(pen);
					painter.drawPoints(flowDots.data(), int(flowDots.size()));
				}
			}
		}
		// The web app's warning sign as a filled triangle with a "!" in the paper colour (a glyph may fall back to a colour
		// emoji): at the top-right corner of a warned part, and in the middle of a net with a bus or domain mismatch
		// (busNets(); T-081), edit mode too.
		std::vector<QPointF> signs;
		for (const QRectF& box : warnings)
			signs.emplace_back(box.right() - kWarningInset, box.top() + kWarningInset);
		for (const BusNets::Marker& marker : buses->markers)
			if (marker.sheet == m_sheet && margin.contains(marker.position))
				signs.push_back(marker.position);
		for (const QPointF& centre : signs)
		{
			const double half = kWarningSize / 2;
			const double height = kWarningSize * 0.866;
			QPolygonF triangle;
			triangle << centre + QPointF(0, -height / 2) << centre + QPointF(half, height / 2) << centre + QPointF(-half, height / 2);
			painter.setPen(linePen(m_theme.warn, kPixel));
			painter.setBrush(m_theme.warn);
			painter.drawPolygon(triangle);
			painter.setBrush(Qt::NoBrush);
			painter.setPen(linePen(m_theme.bg, 1.6 * kPixel));
			painter.drawLine(centre + QPointF(0, -height * 0.18), centre + QPointF(0, height * 0.14));
			painter.drawPoint(centre + QPointF(0, height * 0.32));
		}
		CS_RENDER_PROFILING_END_BLOCK;

		painter.restore();
	}

	bool StaticLayerCache::Key::sameContent(const Key& other) const
	{
		return project == other.project && block == other.block && stamp == other.stamp && sheet == other.sheet && theme == other.theme
			&& language == other.language && revisions == other.revisions && standard == other.standard && selection == other.selection
			&& references == other.references;
	}

	bool StaticLayerCache::Key::operator==(const Key& other) const
	{
		return project == other.project && block == other.block && stamp == other.stamp && sheet == other.sheet && gridMm == other.gridMm
			&& theme == other.theme && grid == other.grid && texts == other.texts && pageMode == other.pageMode && transform == other.transform
			&& pixels == other.pixels && devicePixelRatio == other.devicePixelRatio && language == other.language && blockName == other.blockName
			&& properties == other.properties && revisions == other.revisions && tags == other.tags && standard == other.standard
			&& selection == other.selection && benchSymbols == other.benchSymbols && unbound == other.unbound && references == other.references;
	}

	void StaticLayerCache::paint(QPainter& painter, const SheetRenderer& renderer, const QRectF& visible)
	{
		CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		const QPaintDevice* device = painter.device();
		const QTransform transform = painter.worldTransform();
		if (!device || !transform.isInvertible())
		{
			renderer.paint(painter, visible);
			return;
		}
		const qreal ratio = device->devicePixelRatioF();
		// The device in logical pixels: a widget measures itself so, an image or pixmap in device pixels.
		QSizeF logical(device->width(), device->height());
		if (device->devType() == QInternal::Image || device->devType() == QInternal::Pixmap)
			logical /= ratio;
		Key key{ &renderer.m_project,
				 renderer.m_block.id(),
				 renderer.m_block.stamp(),
				 renderer.m_sheet,
				 renderer.m_block.name,
				 renderer.m_project.properties,
				 renderer.m_project.settings.gridMm,
				 &renderer.m_theme,
				 renderer.m_gridVisible,
				 renderer.m_textsVisible,
				 renderer.m_pageMode,
				 renderer.m_language,
				 transform,
				 QSize(int(std::lround(logical.width() * ratio)), int(std::lround(logical.height() * ratio))),
				 ratio };
		key.revisions.reserve(renderer.m_project.definitions().size() + 1);
		key.revisions.push_back(renderer.m_block.stamp());
		for (const auto& entry : renderer.m_project.definitions())
			key.revisions.push_back(entry.second.stamp());
		key.tags = renderer.m_project.settings.tags;
		key.standard = renderer.m_standard;
		key.selection = renderer.m_selection;
		key.benchSymbols = renderer.m_benchSymbols;
		key.unbound = unboundText();
		if (renderer.m_textsVisible)
			key.references = crossReferenceLayout(renderer.m_project, renderer.m_block, renderer.m_sheet, renderer.m_standard);
		if (m_image.isNull() || !(key == m_key))
		{
			CS_RENDER_PROFILING_BLOCK("draw static layers", CS_COLOR_STAGE_2);
			if (m_image.size() != key.pixels)
				m_image = QImage(key.pixels, QImage::Format_ARGB32_Premultiplied);
			m_image.setDevicePixelRatio(ratio);
			m_image.fill(Qt::transparent);
			QPainter cached(&m_image);
			cached.setWorldTransform(transform);
			// The whole device and a pixel more around it, so that the fills cover every pixel of the image whatever
			// rounding the inverted transform has: an opaque image blends like painting directly.
			renderer.paintStatic(cached, transform.inverted().mapRect(QRectF(QPointF(-1, -1), logical + QSizeF(2, 2))));
			if (!m_occupied || !key.sameContent(m_occupiedKey))
			{
				m_occupied = renderer.occupancy();
				m_occupiedKey = key;
			}
			renderer.bakeTexts(cached, transform.inverted().mapRect(QRectF(QPointF(0, 0), logical)), *m_occupied, m_baked);
			cached.end();
			m_image.setDevicePixelRatio(1);
			m_key = std::move(key);
			++m_renders;
		}
		// Copied pixel for pixel: the image at ratio 1 under the inverse of the device's ratio is the unscaled blit (an
		// image at a fractional ratio goes through the scaling path and may come out a hair off).
		painter.save();
		painter.setWorldTransform(QTransform::fromScale(1 / ratio, 1 / ratio));
		painter.drawImage(QPointF(0, 0), m_image);
		painter.restore();
		renderer.paintDynamic(painter, visible, &m_baked);
	}

	void StaticLayerCache::clear()
	{
		m_image = QImage();
		m_key = Key();
		m_baked.clear();
		m_occupied.reset();
		m_occupiedKey = Key();
	}

	void setFlowDotStampsEnabled(bool on)
	{
		flowDotStampsOn = on;
	}

	std::shared_ptr<const std::vector<QPoint>> junctionDots(const Project& project, const Definition& block, Id sheet)
	{
		CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_3);
		// A revision stands for one content, so equal revisions of the block and of every definition (the parts and
		// their pins) mean equal dots. Comparing them costs one step per definition of the project, not per part.
		std::vector<quint64> revisions;
		revisions.reserve(project.definitions().size() + 1);
		revisions.push_back(block.stamp());
		for (const auto& entry : project.definitions())
			revisions.push_back(entry.second.stamp());

		static std::mutex mutex;
		static std::vector<JunctionEntry> cache;	// most recently used first
		const std::lock_guard<std::mutex> lock(mutex);
		const auto hit = std::find_if(cache.begin(), cache.end(), [&](const JunctionEntry& entry)
									  { return entry.block == block.id() && entry.sheet == sheet && entry.revisions == revisions; });
		if (hit != cache.end())
		{
			std::rotate(cache.begin(), hit, hit + 1);
			return cache.front().dots;
		}

		CS_RENDER_PROFILING_BLOCK("compute junction dots", CS_COLOR_STAGE_4);
		const Sheet* drawn = block.sheet(sheet);
		auto dots = std::make_shared<const std::vector<QPoint>>(drawn ? computeJunctionDots(project, *drawn) : std::vector<QPoint>());
		// A sheet keeps one entry: the stale one goes.
		cache.erase(std::remove_if(cache.begin(), cache.end(),
								   [&](const JunctionEntry& entry) { return entry.block == block.id() && entry.sheet == sheet; }),
					cache.end());
		cache.insert(cache.begin(), JunctionEntry{ block.id(), sheet, std::move(revisions), dots });
		if (cache.size() > kJunctionCacheSize)
			cache.pop_back();
		return dots;
	}

	QString instanceText(const Project& project, const Definition& block, const Instance& instance, const QString& text, const Frame* frame,
						 const InstancePath& blockPath, const QString* tag)
	{
		const Definition* definition = project.definition(instance.definition);
		const auto lookup = [&](const QString& name) -> QString
		{
			if (name == QLatin1String("tag"))
			{
				if (tag)
					return *tag;
				const Device* device = block.device(instance.device());
				if (!device)
					return QString();
				// The designation reads the block from the project; a block outside it (a preview) shows its tag.
				const Sheet* sheet = project.definition(block.id()) ? block.sheetOf(instance.id()) : nullptr;
				return sheet ? deviceDesignation(project, block.id(), sheet->id(), device->id()) : device->tag;
			}
			// A port shows the name of the block pin it makes, a default name (IN1, ...) included (T-067).
			if (name == Keys::kName && definition && definition->kind() == Definition::Kind::Part && definition->behaviour == Keys::kPort)
				if (const std::optional<PinDecl> pin = pinOf(project, block, instance.id()))
					return pin->name;
			const auto value = instance.parameters.find(name);
			if (value != instance.parameters.end())
				return valueText(value->second);
			if (const ParameterDecl* parameter = definition ? definition->parameter(name) : nullptr)
				return valueText(parameter->defaultValue);
			if (frame)
			{
				SignalRef ref;
				ref.path = blockPath;
				ref.kind = SignalRef::Kind::Signal;
				ref.instance = instance.id();
				ref.name = name;
				if (const std::optional<SignalValue> signal = frame->value(ref))
					return valueText(*signal);
			}
			return QString();
		};
		return filled(text, lookup);
	}

	QImage renderSheetImage(const Project& project, const Definition& block, Id sheet, const QRectF& area, double pixelsPerGrid, bool pageMode)
	{
		CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		const QSize size = (area.size() * pixelsPerGrid).toSize();
		if (area.isEmpty() || size.isEmpty())
			return QImage();
		const Theme& theme = Theme::get(Theme::Kind::Print);
		QImage image(size, QImage::Format_ARGB32_Premultiplied);
		image.fill(theme.bg);
		QPainter painter(&image);
		painter.scale(pixelsPerGrid, pixelsPerGrid);
		painter.translate(-area.topLeft());
		SheetRenderer renderer(project, block, sheet, theme);
		renderer.setPageMode(pageMode);
		renderer.paint(painter, area);
		return image;
	}

	QByteArray renderSheetSvg(const Project& project, const Definition& block, Id sheet, const QRectF& area, double pixelsPerGrid, bool pageMode)
	{
		CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		const QSize size = (area.size() * pixelsPerGrid).toSize();
		if (area.isEmpty() || size.isEmpty())
			return QByteArray();
		const Theme& theme = Theme::get(Theme::Kind::Print);
		QBuffer buffer;
		buffer.open(QIODevice::WriteOnly);
		QSvgGenerator generator;
		generator.setOutputDevice(&buffer);
		generator.setSize(size);
		generator.setViewBox(QRect(QPoint(0, 0), size));
		QPainter painter(&generator);
		painter.fillRect(QRectF(QPointF(0, 0), QSizeF(size)), theme.bg);
		painter.scale(pixelsPerGrid, pixelsPerGrid);
		painter.translate(-area.topLeft());
		SheetRenderer renderer(project, block, sheet, theme);
		renderer.setPageMode(pageMode);
		renderer.paint(painter, area);
		painter.end();
		return buffer.data();
	}

	QImage renderThumbnail(const Definition& definition, const QSize& size, const Theme& theme, const QString& standard, const Project* source,
							 const QString& language)
	{
		CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		QImage image(size, QImage::Format_ARGB32_Premultiplied);
		image.fill(Qt::transparent);
		if (size.isEmpty())
			return image;

		// The stand-in box needs a placed instance. A block's pins come from the Port parts on its sheets: those are
		// taken from `source`.
		Project project;
		project.addDefinition(definition);
		if (source && definition.kind() == Definition::Kind::Block)
			for (const Sheet& sheet : definition.sheets())
				for (const Instance& inner : sheet.instances())
					if (!project.definition(inner.definition))
						if (const Definition* used = source->definition(inner.definition))
							project.addDefinition(*used);
		Instance instance;
		instance.definition = definition.id();

		const std::vector<PinDecl> pins = pinsOf(project, definition);
		const Symbol* symbol = symbolOf(definition, standard);
		Symbol appearance;
		QImage picture;
		if (!symbol && definition.kind() == Definition::Kind::Block)
		{
			appearance = blockSymbol(definition, pins, blockSize(project, definition), language.isEmpty() ? defaultLanguage() : language);
			symbol = &appearance;
			picture = blockImage(definition);
		}
		else if (!symbol && isFanOut(definition))
		{
			appearance = fanOutSymbol(pins, theme.busWidth);
			symbol = &appearance;
		}
		QRectF area = instanceBounds(project, instance, standard);
		for (const PinDecl& pin : pins)
			area |= QRectF(QPointF(pin.position) - QPointF(0.05, 0.05), QSizeF(0.1, 0.1));	// a QRectF without size unites as nothing
		area.adjust(-0.2, -0.2, 0.2, 0.2);
		const double scale = std::min(size.width() / area.width(), size.height() / area.height());

		QPainter painter(&image);
		painter.setRenderHint(QPainter::Antialiasing);
		painter.translate(size.width() / 2.0, size.height() / 2.0);
		painter.scale(scale, scale);
		painter.translate(-area.center());
		if (symbol)
		{
			Fonts fonts;
			SymbolContext context;
			context.theme = &theme;
			context.fonts = &fonts;
			context.base = painter.worldTransform();
			context.resources = &definition.resources;
			drawSymbol(painter, *symbol, context);
			drawImageFitted(painter, picture, blockImageArea(pins, blockSize(project, definition)));
		}
		else
		{
			const QRectF box = standInBox(project, instance);
			for (const PinDecl& pin : pins)
			{
				const QPointF position(pin.position);
				const QPointF end(std::clamp(position.x(), box.left(), box.right()), std::clamp(position.y(), box.top(), box.bottom()));
				painter.setPen(linePen(theme.ink));
				painter.drawLine(position, end);
			}
			painter.setBrush(theme.fill);
			painter.drawRect(box);
		}
		painter.end();
		return image;
	}
}
