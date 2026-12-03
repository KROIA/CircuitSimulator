// @file SheetRenderer.cpp
// @brief The sheet renderer: paper and grid, frame and title block, sheet graphics and images, wires (bus nets thick)
// and junction dots, labels, symbols (blocks without one from
// their appearance, fan-outs from their pins, stand-in boxes for other parts without one), text fields, tags and
// terminal designations, simulation overlays and bus mismatch markers; and symbol thumbnails.
#include "render/SheetRenderer.h"
#include "model/Binding.h"
#include "model/Designation.h"
#include "model/Keys.h"
#include "model/BusNets.h"
#include "render/HitTest.h"
#include "render/Overlays.h"
#include "render/Probe.h"
#include "render/WireStyles.h"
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
#include <QRegularExpression>
#include <QSvgGenerator>
#include <algorithm>
#include <atomic>
#include <climits>
#include <cmath>
#include <cstring>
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
		constexpr double kTerminalAlong = 10 * kPixel;	// terminal designation: along the lead from the pin (0.72 high, T-189)
		constexpr double kTerminalAside = 6 * kPixel;	// and beside it
		constexpr double kSelectedWire = 4 * kPixel;	// selected wire width
		constexpr int kBackdropAlpha = 0x2a;			// selection backdrop, as the web app's colour + '2a'
		constexpr QPointF kPartBackdrop(8 * kPixel, 4 * kPixel);	// a selected part's backdrop beyond its box (T-160)
		constexpr double kOverCurrentWidth = 6 * kPixel;	// the mark over an over-current segment
		constexpr double kOverCurrentAlpha = 0.6;
		constexpr double kWarningInset = 4 * kPixel;		// the warning sign: its centre from the top-right corner of the part
		constexpr double kWarningSize = 14 * kPixel;		// its side
		constexpr double kLinkWidth = 1.5 * kPixel;			// dashed link line from a selected coil to its contacts
		constexpr double kBadgeSize = 0.5;					// the value badge's text height on an int or real net (T-201)

		constexpr double kGlyphDelayScale = 0.5;	// the delay mark on a contact mirror's glyph, of its symbol size (T-190)

		// The delay mark on a glyph's blade from `pivot` to `tip`, with the painter's pen (T-190).
		void drawGlyphDelayMark(QPainter& painter, const QPointF& pivot, const QPointF& tip, ContactDelay delay)
		{
			for (const SymbolShape& shape : delayMarkShapes(pivot, tip, delay, kGlyphDelayScale))
				painter.drawPath(shapeOutline(shape));
		}

		// The head of a contact mirror column (T-111) in `box`, with the painter's pen: a make contact (NO), a break
		// contact with its seat (NC), a main contact as a make contact with the arc of a main pole. The blade of a
		// timer's mirror carries the delay mark (T-190).
		void drawContactGlyph(QPainter& painter, const QRectF& box, CrossReferenceContact::Kind kind, ContactDelay delay)
		{
			const double x = box.center().x();
			const double top = box.top();
			const double bottom = box.bottom();
			const double stub = box.height() / 4;
			painter.drawLine(QPointF(x, top), QPointF(x, top + stub));
			painter.drawLine(QPointF(x, bottom), QPointF(x, bottom - stub));
			if (kind == CrossReferenceContact::Kind::NormallyClosed)
			{
				const QPointF pivot(x, bottom - stub);
				const QPointF tip(x + box.width() * 0.42, top + stub * 0.7);
				painter.drawLine(QPointF(x, top + stub), QPointF(x + box.width() * 0.48, top + stub));	// crossed by the blade (08 section 3.1)
				painter.drawLine(pivot, tip);
				drawGlyphDelayMark(painter, pivot, tip, delay);
				return;
			}
			const QPointF pivot(x, bottom - stub);
			const QPointF tip(x - box.width() * 0.38, top + stub * 1.2);
			painter.drawLine(pivot, tip);
			drawGlyphDelayMark(painter, pivot, tip, delay);
			if (kind == CrossReferenceContact::Kind::Main)
			{
				const double radius = box.width() / 8;
				painter.drawArc(QRectF(x - radius, top + stub - radius, 2 * radius, 2 * radius), 180 * 16, 180 * 16);
			}
		}

		// The symbol `instance` is drawn with (T-190): for a follower bound to a device in `delays` (deviceDelays()) its
		// symbol with the delay mark, built into `delayed`; else `symbol`.
		const Symbol* withDelayMark(const Symbol* symbol, const Definition* definition, const Instance& instance,
									const std::map<Id, ContactDelay>& delays, Symbol& delayed)
		{
			if (!symbol || !definition || instance.device() == 0 || !isFollower(*definition))
				return symbol;
			const auto found = delays.find(instance.device());
			if (found == delays.end())
				return symbol;
			delayed = delayedContactSymbol(*symbol, found->second);
			return &delayed;
		}

		// The backdrop of an instance: its box grown by 4 px across and 2 px along, rounded.
		QRectF backdropOf(const QRectF& box)
		{
			return box.adjusted(-4 * kPixel, -2 * kPixel, 4 * kPixel, 2 * kPixel);
		}

		// A selected part's backdrop (T-160): twice the margin of a label's, so the band around a block's filled body
		// (and around any part) reads clearly at normal zoom.
		QRectF partBackdropOf(const QRectF& box)
		{
			return box.adjusted(-kPartBackdrop.x(), -kPartBackdrop.y(), kPartBackdrop.x(), kPartBackdrop.y());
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
				if (const Definition* definition = project.definitionOf(instance))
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

		// The stroke of a logic net with `value` while simulating (T-201, D-065 Q6): a bit by logicHigh / logicLow, an int
		// or real net in logicData, X in `warn`, Z dashed in `dead`.
		Stroke logicStroke(const Theme& theme, const LogicValue& value)
		{
			Stroke stroke;
			stroke.logic = true;
			switch (value.kind)
			{
			case LogicValue::Kind::Bit:
				stroke.colour = value.integer != 0 ? theme.logicHigh : theme.logicLow;
				break;
			case LogicValue::Kind::Int:
			case LogicValue::Kind::Real:
				stroke.colour = theme.logicData;
				break;
			case LogicValue::Kind::X:
				stroke.colour = theme.warn;
				break;
			case LogicValue::Kind::Z:
			default:
				stroke.colour = theme.dead;
				stroke.dashed = true;
				break;
			}
			return stroke;
		}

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
				if (it != m_nodes.end())
					if (const LogicValue* value = logicValue(it->second))
						return logicStroke(m_theme, *value);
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
			// The value of the logic net of `node` (T-201); nullptr off logic nets.
			const LogicValue* logicValue(int node) const
			{
				const int net = m_frame->model ? m_frame->model->logicNet(node) : -1;
				return net >= 0 && std::size_t(net) < m_frame->logicValues.size() ? &m_frame->logicValues[std::size_t(net)] : nullptr;
			}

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

		// A number parameter in a text (T-181): from 0.01 to below 10000 in magnitude (and 0) as valueText(), so the texts
		// of the usual values read as before; outside that range the mantissa of the engineering notation, with its SI
		// prefix (p n µ m k M G) in `prefix`: 1e-05 -> "10" and "µ", 22000 -> "22" and "k".
		QString parameterNumberText(double value, QString& prefix)
		{
			const double magnitude = std::abs(value);
			if (magnitude == 0 || !std::isfinite(value) || (magnitude >= 0.01 && magnitude < 10000))
				return QString::number(value, 'g', 12);
			static const QString prefixes[] = { QStringLiteral("p"), QStringLiteral("n"), QString(QChar(0x00B5)), QStringLiteral("m"),
												QString(),			  QStringLiteral("k"), QStringLiteral("M"),		  QStringLiteral("G") };
			int exponent = std::clamp(int(std::floor(std::log10(magnitude) / 3)) * 3, -12, 9);
			QString text = QString::number(value / std::pow(10.0, exponent), 'g', 9);
			if (std::abs(text.toDouble()) >= 1000 && exponent < 9)	// rounded up to the next prefix
			{
				exponent += 3;
				text = QString::number(value / std::pow(10.0, exponent), 'g', 9);
			}
			prefix = prefixes[(exponent + 12) / 3];
			return text;
		}

		// Replaces every "{name}" of `text` by lookup(name, prefix). A lookup that sets an SI prefix (T-181) joins it to
		// the unit that follows after one space: "{capacitance} F" -> "10 µF"; without a unit it follows the number.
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
				QString prefix;
				out += lookup(text.mid(open + 1, close - open - 1), prefix);
				i = close + 1;
				if (prefix.isEmpty())
					continue;
				const bool unit = i + 1 < text.size() && text[i] == QLatin1Char(' ') && !text[i + 1].isSpace() && text[i + 1] != QLatin1Char('{');
				if (unit)
				{
					out += QLatin1Char(' ');
					++i;
				}
				out += prefix;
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

		// Dots as stamps (I-018 flow dots, I-024 junction dots). QPainter strokes each point of a wide pen through the
		// stroker and the rasterizer, about 5 us a dot (15 ms for the 2900 flow dots of a documented sheet at fit zoom),
		// and fills an antialiased ellipse not much faster. On a raster device under a plain, uniform scale and
		// translation, the dot's coverage is drawn once per sub-pixel phase (kStampPhases per device pixel in x and y)
		// into a small mask, in white with the same pen or brush and scale; a colour turns a mask into a stamp by
		// multiplying the premultiplied colour with its coverage, as the raster engine blends a solid fill. Each dot
		// copies the stamp of its phase 1:1 to its device pixel; it sits at most 1 / (2 kStampPhases) pixel off the drawn
		// dot. Masks are kept per shape, size and scale (a zoom step draws a new set, about 0.3 ms), stamps per mask set
		// and colour, coloured on first use of a phase. False when the painter does not qualify (print, PDF, SVG, a
		// turned view, a dot over kMaxStampDiameter pixels): the caller draws the dots.
		constexpr int kStampPhases = 8;
		constexpr double kMaxStampDiameter = 48;	// device pixels
		constexpr std::size_t kMaskSets = 6;
		constexpr std::size_t kColourSets = 32;
		std::atomic<bool> flowDotStampsOn{ true };
		std::atomic<bool> junctionDotStampsOn{ true };
		std::atomic<bool> gridDirectOn{ true };

		// Grid dots written straight into a raster image (I-039), with the pixels QPainter::fillRect(QRectF, QColor) gives
		// an antialiased square under a scale (Qt 6 QRasterPaintEngine::fillRect -> QRasterizer::rasterizeLine: a coverage
		// per column in 16.16 fixed point times the row's covered height; an opaque colour blended as Source,
		// c + BYTE_MUL(dest, 255 - coverage) for spans up to 16 pixels), without the painter's cost per call (about 0.4 us
		// a dot, 5000 dots on an A3 page). Used only where that is exactly what the raster engine does: an
		// ARGB32_Premultiplied image of its own (not shared), no clipping, full opacity, SourceOver, antialiasing, an opaque
		// colour, a device transform that only scales and moves. A dot not wholly inside the image, a pixel off its edge,
		// or wider than 14 pixels is left to fillRect(). TST_staticLayerCache::directGridPixelIdentical compares both ways.
		class GridWriter
		{
		public:
			// Not active() when the painter does not qualify.
			GridWriter(QPainter& painter, const QColor& colour)
			{
				QPaintDevice* device = painter.device();
				const QPaintEngine* engine = painter.paintEngine();
				if (!gridDirectOn.load(std::memory_order_relaxed) || !device || device->devType() != QInternal::Image || !engine
					|| engine->type() != QPaintEngine::Raster || painter.hasClipping() || !engine->systemClip().isEmpty() || painter.opacity() != 1.0
					|| painter.compositionMode() != QPainter::CompositionMode_SourceOver || !painter.testRenderHint(QPainter::Antialiasing)
					|| colour.alpha() != 255 || painter.deviceTransform().type() > QTransform::TxScale)
					return;
				QImage* image = static_cast<QImage*>(device);
				if (image->format() != QImage::Format_ARGB32_Premultiplied || !image->isDetached() || image->width() < 4 || image->height() < 4)
					return;
				m_image = image;
				m_matrix = painter.deviceTransform();
				m_colour = colour.rgba();
				m_bits = image->bits();
				m_stride = image->bytesPerLine();
			}

			bool active() const { return m_image != nullptr; }

			// Draws the square `rect` (grid units); false when the caller must fill it with the painter.
			bool fill(const QRectF& rect)
			{
				using Fixed = qint64;	// QScFixed on a 64-bit build: 16.16
				constexpr Fixed kOne = 65536;
				const auto toFixed = [](qreal x) -> Fixed
				{
					const qreal scaled = x * kOne;
					if (scaled > qreal(INT_MAX) * kOne)
						return Fixed(INT_MAX) * kOne;
					if (scaled < qreal(INT_MIN) * kOne)
						return Fixed(INT_MIN) * kOne;
					return Fixed(scaled);
				};
				const auto same26Dot6 = [](qreal a, qreal b) { return int((b - a) * 64.) == 0; };

				// QRasterPaintEngine::fillRect(const QRectF&, QSpanData*), antialiased, no shear.
				const QRectF nr = rect.normalized();
				if (nr.isEmpty())
					return true;
				const QPointF a = m_matrix.map((nr.topLeft() + nr.bottomLeft()) * 0.5f);
				const QPointF b = m_matrix.map((nr.topRight() + nr.bottomRight()) * 0.5f);
				qreal width = nr.height() / nr.width();
				// QRasterizer::rasterizeLine(a, b, width): within the image no clipping changes the line.
				if (a == b || !(width > 0.0))
					return true;
				const qreal half = qAbs(b.x() - a.x()) * width * 0.5;
				if (std::min(a.x(), b.x()) < 1 || std::max(a.x(), b.x()) > m_image->width() - 1 || a.y() - half < 1 || a.y() + half > m_image->height() - 1
					|| qAbs(b.x() - a.x()) > 14 || 2 * half > 14 || !same26Dot6(a.y(), b.y()))
					return false;
				QPointF pa = a;
				QPointF pb = b;
				{
					const qreal x = (pa.x() + pb.x()) * 0.5f;
					const qreal dx = qAbs(pb.x() - pa.x()) * 0.5f;
					const qreal y = pa.y();
					const qreal dy = width * dx;
					pa = QPointF(x, y - dy);
					pb = QPointF(x, y + dy);
					width = 1 / width;
				}
				if (!same26Dot6(pa.x(), pb.x()))
					return false;
				if (pa.y() > pb.y())
					std::swap(pa, pb);
				const qreal dy = pb.y() - pa.y();
				const qreal halfWidth = 0.5f * width * dy;
				const qreal left = pa.x() - halfWidth;
				const qreal right = pa.x() + halfWidth;
				if (same26Dot6(left, right) || same26Dot6(pa.y(), pb.y()))
					return true;
				const int iLeft = int(left);
				const int iRight = int(right);
				const Fixed leftWidth = Fixed(iLeft + 1) * kOne - toFixed(left);
				const Fixed rightWidth = toFixed(right) - Fixed(iRight) * kOne;
				Fixed coverage[3];
				int x[3];
				int len[3];
				int n = 1;
				if (iLeft == iRight)
				{
					coverage[0] = leftWidth == kOne ? rightWidth * 255 : (rightWidth + leftWidth - kOne) * 255;
					x[0] = iLeft;
					len[0] = 1;
				}
				else
				{
					coverage[0] = leftWidth * 255;
					x[0] = iLeft;
					len[0] = 1;
					if (leftWidth == kOne)
						len[0] = iRight - iLeft;
					else if (iRight - iLeft > 1)
					{
						coverage[1] = Fixed(255) * kOne;
						x[1] = iLeft + 1;
						len[1] = iRight - iLeft - 1;
						++n;
					}
					if (rightWidth)
					{
						coverage[n] = rightWidth * 255;
						x[n] = iRight;
						len[n] = 1;
						++n;
					}
				}
				const Fixed top = Fixed(int(pa.y())) * kOne;
				const Fixed bottom = Fixed(int(pb.y())) * kOne;
				const Fixed yPa = toFixed(pa.y());
				const Fixed yPb = toFixed(pb.y());
				for (Fixed yFP = top; yFP <= bottom; yFP += kOne)
				{
					const Fixed rowHeight = std::min(yFP + kOne, yPb) - std::max(yFP, yPa);
					quint32* row = reinterpret_cast<quint32*>(m_bits + qsizetype(yFP >> 16) * m_stride);
					for (int i = 0; i < n; ++i)
					{
						const int cover = int((qint64(rowHeight) * qint64(coverage[i])) >> 16 >> 16);
						if (cover <= 0 || len[i] <= 0)
							continue;
						blend(row + x[i], len[i], cover);
					}
				}
				return true;
			}

		private:
			// Qt's BYTE_MUL: each 8-bit channel of `x` times `a` / 255, rounded as the raster engine rounds.
			static quint32 byteMul(quint32 x, quint32 a)
			{
				quint32 t = (x & 0xff00ff) * a;
				t = (t + ((t >> 8) & 0xff00ff) + 0x800080) >> 8;
				t &= 0xff00ff;
				x = ((x >> 8) & 0xff00ff) * a;
				x = (x + ((x >> 8) & 0xff00ff) + 0x800080);
				x &= 0xff00ff00;
				return x | t;
			}

			// blend_color_argb() for an opaque colour (Source): a span of `length` pixels at `coverage`.
			void blend(quint32* target, int length, int coverage) const
			{
				if (coverage >= 255)
				{
					std::fill(target, target + length, m_colour);
					return;
				}
				const quint32 c = byteMul(m_colour, quint32(coverage));
				const quint32 inverse = quint32(255 - coverage);
				for (int i = 0; i < length; ++i)
					target[i] = c + byteMul(target[i], inverse);
			}

			QImage* m_image = nullptr;
			QTransform m_matrix;
			quint32 m_colour = 0;
			uchar* m_bits = nullptr;
			qsizetype m_stride = 0;
		};

		// A flow dot is a point of a round-capped pen, a junction dot a filled disc; `size` across (grid units).
		enum class DotShape
		{
			Point,
			Disc
		};

		struct StampedDot
		{
			QPointF at;		// sheet coordinates
			QRgb colour;	// not premultiplied
		};

		// One channel of Qt's BYTE_MUL: `value` * `alpha` / 255, rounded as the raster engine does.
		inline uint byteMul(uint value, uint alpha)
		{
			const uint t = value * alpha;
			return (t + (t >> 8) + 0x80) >> 8;
		}

		bool drawDotStamps(QPainter& painter, DotShape shape, double size, const std::vector<StampedDot>& dots)
		{
			const QPaintEngine* engine = painter.paintEngine();
			const QTransform device = painter.deviceTransform();
			const double scale = device.m11();
			if (!engine || engine->type() != QPaintEngine::Raster || device.type() > QTransform::TxScale || device.m22() != scale || scale <= 0
				|| size * scale > kMaxStampDiameter)
				return false;
			if (dots.empty())
				return true;

			struct Masks
			{
				DotShape shape = DotShape::Point;
				double size = 0;
				double scale = 0;
				int half = 0;				// the centre pixel, with room for the antialiasing
				// Row-major by phase: y * kStampPhases + x; white, alpha = coverage. Null until a dot needs the phase
				// (T-184): the first frame of a new zoom draws only the phases it shows.
				std::vector<QImage> masks;
			};
			struct Stamps
			{
				std::shared_ptr<const Masks> masks;
				QRgb colour = 0;
				std::vector<QImage> stamps;	// as `masks`; null until a dot needs the phase
			};
			static std::mutex mutex;
			static std::vector<std::shared_ptr<Masks>> maskCache;	// most recently used first
			static std::vector<Stamps> stampCache;						// most recently used first
			const std::lock_guard<std::mutex> lock(mutex);
			auto masksFound = std::find_if(maskCache.begin(), maskCache.end(), [&](const std::shared_ptr<Masks>& set)
										   { return set->shape == shape && set->size == size && set->scale == scale; });
			if (masksFound == maskCache.end())
			{
				auto set = std::make_shared<Masks>();
				set->shape = shape;
				set->size = size;
				set->scale = scale;
				set->half = int(std::ceil(size * scale / 2)) + 2;
				set->masks.resize(kStampPhases * kStampPhases);
				maskCache.insert(maskCache.begin(), std::move(set));
				if (maskCache.size() > kMaskSets)
					maskCache.pop_back();
			}
			else
				std::rotate(maskCache.begin(), masksFound, masksFound + 1);
			const std::shared_ptr<Masks> masks = maskCache.front();
			const int half = masks->half;
			// The coverage of a dot at sub-pixel phase (x, y), drawn the first time it is needed.
			const auto maskOf = [&](std::size_t phase) -> const QImage&
			{
				QImage& mask = masks->masks[phase];
				if (!mask.isNull())
					return mask;
				CS_RENDER_PROFILING_BLOCK("dot stamp mask", CS_COLOR_STAGE_4);
				const int side = 2 * half + 1;
				mask = QImage(side, side, QImage::Format_ARGB32_Premultiplied);
				mask.fill(Qt::transparent);
				QPainter drawn(&mask);
				drawn.setRenderHint(QPainter::Antialiasing);
				drawn.translate(half + double(phase % kStampPhases) / kStampPhases, half + double(phase / kStampPhases) / kStampPhases);
				drawn.scale(scale, scale);
				if (shape == DotShape::Point)
				{
					QPen pen(Qt::white, size);
					pen.setCapStyle(Qt::RoundCap);
					drawn.setPen(pen);
					drawn.drawPoint(QPointF(0, 0));
				}
				else
				{
					drawn.setPen(Qt::NoPen);
					drawn.setBrush(Qt::white);
					drawn.drawEllipse(QPointF(0, 0), size / 2, size / 2);
				}
				drawn.end();
				return mask;
			};

			// The stamps of `colour`, most recently used first; `last` saves the search while the colour stays.
			Stamps* last = nullptr;
			const auto stampsOf = [&](QRgb colour) -> Stamps&
			{
				if (last && last->colour == colour)
					return *last;
				auto found = std::find_if(stampCache.begin(), stampCache.end(),
										  [&](const Stamps& set) { return set.masks == masks && set.colour == colour; });
				if (found == stampCache.end())
				{
					stampCache.insert(stampCache.begin(), Stamps{ masks, colour, std::vector<QImage>(kStampPhases * kStampPhases) });
					if (stampCache.size() > kColourSets)
						stampCache.pop_back();
				}
				else
					std::rotate(stampCache.begin(), found, found + 1);
				last = &stampCache.front();
				return *last;
			};

			// Device pixels 1:1: undo the device pixel ratio the painter puts under its world transform.
			painter.save();
			painter.setWorldTransform((painter.worldTransform().inverted() * device).inverted());
			for (const StampedDot& dot : dots)
			{
				const QPointF at = device.map(dot.at);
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
				const std::size_t phase = std::size_t(phaseY * kStampPhases + phaseX);
				Stamps& stamps = stampsOf(dot.colour);
				QImage& stamp = stamps.stamps[phase];
				if (stamp.isNull())
				{
					const QImage& mask = maskOf(phase);
					stamp = QImage(mask.size(), QImage::Format_ARGB32_Premultiplied);
					const QRgb colour = qPremultiply(dot.colour);
					for (int row = 0; row < mask.height(); ++row)
					{
						const QRgb* from = reinterpret_cast<const QRgb*>(mask.constScanLine(row));
						QRgb* to = reinterpret_cast<QRgb*>(stamp.scanLine(row));
						for (int column = 0; column < mask.width(); ++column)
						{
							const uint coverage = qAlpha(from[column]);
							to[column] = qRgba(int(byteMul(uint(qRed(colour)), coverage)), int(byteMul(uint(qGreen(colour)), coverage)),
											   int(byteMul(uint(qBlue(colour)), coverage)), int(byteMul(uint(qAlpha(colour)), coverage)));
						}
					}
				}
				painter.drawImage(QPoint(x - half, y - half), stamp);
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
			filled(text, [&](const QString& name, QString&)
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

		// A circle with a glow rule (T-163).
		bool glows(const SymbolShape& shape)
		{
			return shape.type == SymbolShape::Type::Circle
				&& std::any_of(shape.rules.begin(), shape.rules.end(), [](const SymbolRule& rule) { return rule.target == SymbolRule::Target::Glow; });
		}

		// The widest text a text shape shows, for its reach: its own text, and for a value text (T-178) each format with
		// every placeholder as a wide reading ("-888.88 M") or the no-value dash.
		QString widestText(const SymbolShape& shape)
		{
			QString widest = shape.text;
			for (const SymbolRule& rule : shape.rules)
			{
				if (rule.kind != SymbolRule::Kind::Proportional || rule.target != SymbolRule::Target::Text)
					continue;
				static const QRegularExpression placeholder(QStringLiteral("\\{[^}]*\\}"));
				QString sample = rule.format;
				sample.replace(placeholder, QStringLiteral("-888.88 M"));
				for (const QString& candidate : { sample, noValueText() })
					if (candidate.size() > widest.size())
						widest = candidate;
			}
			return widest;
		}

		// `glow` false: without the glow of a lit circle (the caller adds it as a disc).
		Reach shapeReach(const SymbolShape& shape, int turns, bool mirrored, bool glow = true)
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
				const QRectF box = uprightTextBox(QPointF(), widestText(shape), anchor, size, shape.bold ? QFont::Bold : QFont::Normal, angle)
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
				// The glow of a lit circle (T-163) reaches kGlowReach radii from its centre.
				if (glow && glows(shape))
				{
					const double halo = shape.radius * kGlowReach + kPixel;
					reach.box |= QRectF(shape.position - QPointF(halo, halo), QSizeF(2 * halo, 2 * halo));
				}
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
				// The box first: the arguments may be evaluated right to left, the moved path would be empty.
				const QRectF box = region.boundingRect();
				occupied.add(box, 0, std::move(region));
				return true;
			}
			// The glow of a lit circle that does not move, scale or turn as the disc it fills (T-184, I-038): the texts
			// beside a lamp that its box's corners reach stay baked.
			const bool glowDisc = glows(shape)
				&& std::none_of(shape.rules.begin(), shape.rules.end(), [](const SymbolRule& rule)
								{
									return rule.target == SymbolRule::Target::Offset || rule.target == SymbolRule::Target::Scale
										|| rule.target == SymbolRule::Target::Rotation;
								});
			const Reach reach = shapeReach(shape, turns, instance.mirrored, !glowDisc);
			if (reach.unbounded)
				return false;
			if (!reach.box.isNull())
				occupied.add(placement.mapRect(reach.box));
			if (glowDisc)
			{
				const double glow = shape.radius * kGlowReach + kPixel;
				QPainterPath disc;
				disc.addEllipse(placement.map(shape.position), glow, glow);
				const QRectF box = disc.boundingRect();
				occupied.add(box, 0, std::move(disc));
			}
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

		// One cell of a title block table: its rectangle in mm in the table's reference size (scaled to the block's
		// actual size), the titleBlockFields() key it shows (nullptr: a caption only, e.g. a table header; "logo": the
		// project's logo image), its caption (nullptr: none) and the value's text height.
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
		// document identity and the page in the document (T-166: "page", set by setDocumentPage(), not a
		// titleBlockFields() key).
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
			{ 130, 30, 50, 10, "page", QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Page"), 3.5, true },
		};

		// The compact layout's bottom strip (T-218, Review 3 item 8), 400 x 20 mm scaled to the frame's width: the
		// company and its address; the title and the sheet name; a revision table of 3 rows; plant, plant section and
		// project above the drawing number and the circuit; the page in the document.
		constexpr double kStripRefWidthMm = 400.0;
		constexpr TitleCell kStripCells[] = {
			{ 0, 0, 70, 10, "company", QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Company"), 3.5, true },
			{ 0, 10, 70, 10, "address", QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Address"), 2.5, false },
			{ 70, 0, 105, 12, "title", QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Title"), 3.5, true },
			{ 70, 12, 105, 8, "sheetName", QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Sheet name"), 2.5, false },
			{ 175, 0, 12, 5, nullptr, QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Index"), 0, false },
			{ 187, 0, 30, 5, nullptr, QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Date"), 0, false },
			{ 217, 0, 30, 5, nullptr, QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Name"), 0, false },
			{ 175, 5, 12, 5, "revision1.index", nullptr, 2.5, false },
			{ 187, 5, 30, 5, "revision1.date", nullptr, 2.5, false },
			{ 217, 5, 30, 5, "revision1.name", nullptr, 2.5, false },
			{ 175, 10, 12, 5, "revision2.index", nullptr, 2.5, false },
			{ 187, 10, 30, 5, "revision2.date", nullptr, 2.5, false },
			{ 217, 10, 30, 5, "revision2.name", nullptr, 2.5, false },
			{ 175, 15, 12, 5, "revision3.index", nullptr, 2.5, false },
			{ 187, 15, 30, 5, "revision3.date", nullptr, 2.5, false },
			{ 217, 15, 30, 5, "revision3.name", nullptr, 2.5, false },
			{ 247, 0, 36, 10, "plant", QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Plant"), 2.5, false },
			{ 283, 0, 36, 10, "plantSection", QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Plant section"), 2.5, false },
			{ 319, 0, 36, 10, "project", QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Project"), 2.5, false },
			{ 247, 10, 72, 10, "drawingNumber", QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Drawing number"), 2.5, true },
			{ 319, 10, 36, 10, "circuit", QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Circuit"), 2.5, false },
			{ 355, 0, 45, 20, "page", QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Page"), 3.5, true },
		};

		// The compact layout's header strip (T-218), 400 x 10 mm scaled to the frame's width: the project's logo, the
		// topic (Thema), the subject (Fach) and the page.
		constexpr TitleCell kHeaderCells[] = {
			{ 0, 0, 60, 10, "logo", nullptr, 0, false },
			{ 60, 0, 150, 10, "topic", QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Topic"), 3.5, true },
			{ 210, 0, 130, 10, "subject", QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Subject"), 3.5, true },
			{ 340, 0, 60, 10, "page", QT_TRANSLATE_NOOP("CircuitSimulator::SheetRenderer", "Page"), 2.5, true },
		};

		// A cell table in its reference size in mm, drawn into a rectangle of the layout.
		struct TitleTable
		{
			const TitleCell* begin = nullptr;
			const TitleCell* end = nullptr;
			double width = 0;
			double height = 0;
			QRectF block;	// grid units
		};

		// The cell tables of a layout: the ISO block, or the compact strip and its header strip; none for `none`.
		std::vector<TitleTable> titleTables(const SheetLayout& layout)
		{
			std::vector<TitleTable> tables;
			if (layout.titleBlock.isEmpty())
				return tables;
			if (layout.style == TitleBlockStyle::Iso)
				tables.push_back({ std::begin(kTitleCells), std::end(kTitleCells), SheetFormatMm::kTitleBlockWidth, SheetFormatMm::kTitleBlockHeight,
								   layout.titleBlock });
			else
			{
				tables.push_back({ std::begin(kStripCells), std::end(kStripCells), kStripRefWidthMm, SheetFormatMm::kStripHeight, layout.titleBlock });
				if (!layout.headerStrip.isEmpty())
					tables.push_back({ std::begin(kHeaderCells), std::end(kHeaderCells), kStripRefWidthMm, SheetFormatMm::kHeaderStripHeight,
									   layout.headerStrip });
			}
			return tables;
		}

		// The rectangle of `cell` in grid units in the block of `table`.
		QRectF cellRect(const TitleCell& cell, const TitleTable& table)
		{
			const double sx = table.block.width() / table.width;
			const double sy = table.block.height() / table.height;
			return QRectF(table.block.left() + cell.x * sx, table.block.top() + cell.y * sy, cell.width * sx, cell.height * sy);
		}

		bool isLogoCell(const TitleCell& cell)
		{
			return cell.key && QLatin1String(cell.key) == QLatin1String("logo");
		}

		QPen framePen(const QColor& colour, double width)
		{
			return QPen(colour, width, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin);
		}

		// The value texts of one title block, ready to draw: titleBlockFields() and the page text laid out into
		// kTitleCells, elided to their cells. Kept per block, sheet and block stamp; the project properties, the block's
		// name, the language, the page text and the layout are compared too, because they do not renew the stamp.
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
			QString page;
			QRectF titleBlock;
			QRectF headerStrip;
			TitleBlockStyle style = TitleBlockStyle::Iso;
			double gridMm = 0;
			std::shared_ptr<const std::vector<TitleText>> texts;
		};
		constexpr std::size_t kTitleCacheSize = 8;	// as the junction dots: a few open sheets

		std::shared_ptr<const std::vector<TitleText>> titleTexts(const Project& project, const Definition& block, Id sheet,
																   const SheetLayout& layout, const QString& language, const QString& page, Fonts& fonts)
		{
			CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_3);
			const auto matches = [&](const TitleEntry& entry)
			{
				return entry.block == block.id() && entry.sheet == sheet && entry.stamp == block.stamp() && entry.gridMm == layout.gridMm
					&& entry.titleBlock == layout.titleBlock && entry.headerStrip == layout.headerStrip && entry.style == layout.style
					&& entry.language == language && entry.page == page && entry.name == block.name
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

			std::map<QString, QString> fields = titleBlockFields(project, block.id(), sheet, language);
			fields[QStringLiteral("page")] = page;
			const double mm = 1.0 / layout.gridMm;
			auto texts = std::make_shared<std::vector<TitleText>>();
			for (const TitleTable& table : titleTables(layout))
				for (const TitleCell* cell = table.begin; cell != table.end; ++cell)
				{
					if (!cell->key || isLogoCell(*cell))
						continue;
					const auto field = fields.find(QLatin1String(cell->key));
					if (field == fields.end() || field->second.isEmpty())
						continue;
					const QRectF rect = cellRect(*cell, table);
					TitleText text;
					text.size = cell->valueMm * mm;
					text.bold = cell->bold;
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
			cache.insert(cache.begin(), TitleEntry{ block.id(), sheet, block.stamp(), project.properties, block.name, language, page,
													layout.titleBlock, layout.headerStrip, layout.style, layout.gridMm, texts });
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

	// A text the StaticLayerCache may bake (I-024): `stage` 0 for layer 6, 1 for a cross-reference text (Occupancy).
	struct SheetRenderer::BakeText
	{
		LayerText text;
		QRectF box;	// uprightTextBox()
		int stage = 0;
	};

	namespace Painting
	{
		QString unboundText()
		{
			return QCoreApplication::translate("CircuitSimulator::SheetRenderer", "unbound");
		}

		const Symbol* drawnSymbol(const Project& project, const Definition* definition, const QString& standard, const QString& language,
								  double busWidth, std::map<QUuid, Symbol>& generated)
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
														   : fanOutSymbol(pins, busWidth))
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
			const Definition* definition = m_project.definitionOf(instance);
			if (const Symbol* symbol = drawnSymbol(m_project, definition, m_standard, m_language, m_theme.busWidth, generated))
			{
				placed.push_back({ &instance, definition, symbol });
				continue;
			}
			const QPointF tagAt(box.right() + kTagGap, box.center().y());
			if (m_textsVisible && m_block.device(instance.device()))
			{
				if (const QString& designation = designationOf(instance.id()); !designation.isEmpty())
					tags.push_back({ textKey(instance.id(), kTagText), tagAt, designation, TextAnchor::Left, kTagSize, QFont::DemiBold, m_theme.label });
			}
			else if (m_textsVisible && isUnboundFollower(m_project, instance))
				unbound.push_back({ textKey(instance.id(), kUnboundText), tagAt, unboundText(), TextAnchor::Left, kTagSize, QFont::DemiBold, m_theme.warn });
			if (m_textsVisible && (!definition || definition->kind() == Definition::Kind::Unknown))
				unknown.push_back({ textKey(instance.id(), kUnknownText), box.center(), QStringLiteral("?"), TextAnchor::Center, kLabelSize, QFont::DemiBold,
									m_theme.warn });
			if (m_benchSymbols && definition)
				if (const std::vector<PinDecl> pins = pinsOf(m_project, *definition); !pins.empty())
					pinNames.push_back({ textKey(instance.id(), kPinNameText), QPointF(box.left() - kTagGap, box.top()), pins.front().name, TextAnchor::Right,
										 kPinNameSize, QFont::Normal, m_theme.label });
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
				if (labelHidden(instance, field.key))
					continue;
				// The offset is in the part's frame (D-055): it turns and mirrors with the part.
				const QPointF offset = labelOffset(instance, field.key);
				const bool markUnbound = unboundContact && tagField;
				LayerText text{ textKey(instance.id(), kFieldText + k),
								Geometry::toSheet(instance, field.position + offset),
								markUnbound ? unboundText()
											: instanceText(m_project, m_block, instance, field.text, m_frame, m_blockPath, &designation).trimmed(),
								orientAnchor(field.anchor, turns, instance.mirrored),
								fieldTextSize(field),
								QFont::DemiBold,
								markUnbound ? m_theme.warn : m_theme.label };
				text.live = !markUnbound && liveTemplate(m_project, m_block, instance, part.definition, field.text);
				out.push_back(std::move(text));
			}
			if (!tagShown && (!designation.isEmpty() || unboundContact) && !labelHidden(instance, QStringLiteral("tag")))
				out.push_back({ textKey(instance.id(), kSymbolTagText),
								Geometry::toSheet(instance, QPointF(part.symbol->bounds.right() + kTagGap, 0) + labelOffset(instance, QStringLiteral("tag"))),
								unboundContact ? unboundText() : designation, orientAnchor(TextAnchor::Left, turns, instance.mirrored), kTagSize,
								QFont::DemiBold, unboundContact ? m_theme.warn : m_theme.label });

			// Terminal designations (web app drawComp()): along the lead from the pin, beside it to the left or above,
			// aligned away from the lead. A contact or switch with its tag on the left has them on the right (T-216).
			const double asideX = tagLeftOfContact(*part.definition, *part.symbol) ? 1.0 : -1.0;
			const std::vector<PinDecl> pins = pinsOf(m_project, *part.definition);
			for (std::size_t k = 0; k < pins.size(); ++k)
			{
				const PinDecl& pin = pins[k];
				// Logic pins carry no terminal designation on the sheet (D-065 Q5: no pin names on gates; an FBD box draws
				// its pin names inside, T-201).
				if (pin.domain == Keys::kLogic)
					continue;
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
				const QPointF aside(asideX * std::abs(along.y()), -std::abs(along.x()));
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
				occupied->add(partBackdropOf(instanceBounds(m_project, instance, m_standard)));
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
		if (m_textsVisible)
			for (const LabelLink& link : labelLinks(m_project, m_block, m_sheet, m_selection, m_standard))
			{
				occupied->add(backdropOf(link.box));
				occupied->add(grown(QRectF(link.line.p1(), link.line.p2()).normalized(), kLinkWidth / 2));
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
		const std::map<Id, ContactDelay> delays = deviceDelays(m_project, m_block);
		for (const Instance& instance : sheet->instances())
		{
			const Definition* definition = m_project.definitionOf(instance);
			const std::vector<PinDecl> pins = definition ? pinsOf(m_project, *definition) : std::vector<PinDecl>();
			Symbol delayed;
			if (const Symbol* symbol =
					withDelayMark(drawnSymbol(m_project, definition, m_standard, m_language, m_theme.busWidth, generated), definition, instance, delays, delayed))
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

	std::vector<SheetRenderer::BakeText> SheetRenderer::sheetTexts() const
	{
		CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_2);
		std::vector<BakeText> texts;
		// Text boxes are measured with the fonts only in a GUI application.
		if (!m_block.sheet(m_sheet) || !qobject_cast<QGuiApplication*>(QCoreApplication::instance()))
			return texts;
		const std::shared_ptr<const CrossReferenceLayout> references =
			m_textsVisible ? crossReferenceLayout(m_project, m_block, m_sheet, m_standard) : nullptr;
		const QRectF everywhere(-1e9, -1e9, 2e9, 2e9);
		for (LayerText& text : layerTexts(everywhere, references.get()))
		{
			const QRectF box = uprightTextBox(text.at, text.text, text.anchor, text.size, text.weight, text.angle);
			texts.push_back({ std::move(text), box, 0 });
		}
		if (references)
			for (std::size_t i = 0; i < references->texts.size(); ++i)
			{
				const CrossReferenceText& text = references->texts[i];
				texts.push_back({ LayerText{ referenceTextKey(i), text.at, text.text, text.anchor, kCrossReferenceTextSize, QFont::Normal, m_theme.label },
								  uprightTextBox(text.at, text.text, text.anchor, kCrossReferenceTextSize, QFont::Normal), 1 });
			}
		return texts;
	}

	std::vector<std::size_t> SheetRenderer::bakeable(const std::vector<BakeText>& texts, const Occupancy& occupied, double reach)
	{
		CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_2);
		std::vector<std::size_t> chosen;
		// A text is baked when it is fixed and free; one that is not is drawn later, so it occupies its box for the texts
		// after it.
		Occupancy later;
		for (std::size_t i = 0; i < texts.size(); ++i)
		{
			const BakeText& text = texts[i];
			const QRectF test = text.box.adjusted(-reach, -reach, reach, reach);
			if (text.text.live || occupied.hits(test, text.stage) || later.hits(test))
				later.add(text.box);
			else
				chosen.push_back(i);
		}
		return chosen;
	}

	void SheetRenderer::bakeTexts(QPainter& painter, const std::vector<BakeText>& texts, const std::vector<std::size_t>& chosen, const QRectF& area,
								  double grow) const
	{
		CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_2);
		painter.save();
		painter.setRenderHint(QPainter::Antialiasing);
		const QTransform base = painter.worldTransform();
		Fonts fonts;
		for (const std::size_t index : chosen)
		{
			const BakeText& baked = texts[index];
			if (!area.intersects(baked.box.adjusted(-grow, -grow, grow, grow)))
				continue;
			const LayerText& text = baked.text;
			drawUprightText(painter, fonts, base, text.at, text.text, text.anchor, text.size, text.weight, text.colour, text.angle);
		}
		painter.restore();
	}

	void SheetRenderer::paintPage(QPainter& painter, const QRectF& visible, const SheetLayout& layout) const
	{
		CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_2);
		if (!visible.intersects(layout.paper))
			return;
		const double mm = 1.0 / layout.gridMm;	// grid units per mm
		const QRectF& frame = layout.frame;
		const QRectF margin = visible.adjusted(-1, -1, 1, 1);	// pens reach past the geometry
		const std::vector<TitleTable> tables = titleTables(layout);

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

		// The title block tables on the paper colour, their cells thin, their outlines and the frame thick. The logo
		// cell shows the project's logo fitted (T-218).
		const bool blockVisible = std::any_of(tables.begin(), tables.end(), [&](const TitleTable& table) { return margin.intersects(table.block); });
		if (blockVisible)
		{
			const QImage logo = resourceImage(m_project.properties.logo);
			const double inset = kCellInsetMm * mm;
			for (const TitleTable& table : tables)
			{
				painter.fillRect(table.block, m_theme.bg);
				for (const TitleCell* cell = table.begin; cell != table.end; ++cell)
				{
					const QRectF rect = cellRect(*cell, table);
					painter.drawRect(rect);
					if (!logo.isNull() && isLogoCell(*cell))
						drawImageFitted(painter, logo, rect.adjusted(inset, inset, -inset, -inset));
				}
			}
		}
		painter.setPen(framePen(m_theme.ink, kFrameLineMm * mm));
		painter.drawRect(frame);
		if (blockVisible)
			for (const TitleTable& table : tables)
				painter.drawRect(table.block);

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
		for (const TitleTable& table : tables)
			for (const TitleCell* cell = table.begin; cell != table.end; ++cell)
			{
				if (!cell->caption)
					continue;
				const QRectF rect = cellRect(*cell, table);
				drawUprightText(painter, fonts, base, rect.topLeft() + QPointF(inset, inset * 0.6),
								QCoreApplication::translate("CircuitSimulator::SheetRenderer", cell->caption), TextAnchor::TopLeft, kCaptionMm * mm,
								QFont::Normal, m_theme.label);
			}
		const QString page = m_pageCount > 0 ? pageNumberText(m_pageNumber, m_pageCount) : QString();
		for (const TitleText& text : *titleTexts(m_project, m_block, m_sheet, layout, m_language, page, fonts))
			drawUprightText(painter, fonts, base, text.at, text.text, TextAnchor::BottomLeft, text.size, text.bold ? QFont::Bold : QFont::Normal,
							m_theme.ink);
	}

	double SheetRenderer::wireWidth(Id wire) const
	{
		const std::shared_ptr<const BusNets> nets = busNets(m_project, m_block);
		if (nets->isBusWire(wire))
			return m_theme.busWidth;
		const auto logic = nets->logicWires.find(wire);
		return logic != nets->logicWires.end() ? currentWireStyles().of(logic->second).width * kPixel : kLineWidth;
	}

	QString defaultLanguage()
	{
		return QLocale().language() == QLocale::German ? QStringLiteral("de") : QStringLiteral("en");
	}

	QString pageNumberText(int number, int count)
	{
		return QCoreApplication::translate("CircuitSimulator::PageRenderer", "Page %1 of %2").arg(number).arg(count);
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
		// Page mode: the paper of a sheet with a format on the desk, the grid only in the drawing area (T-218, Review 3
		// item 4: none outside the frame or under the title block strips, the same on every side).
		const Sheet* shown = m_pageMode ? m_block.sheet(m_sheet) : nullptr;
		const SheetLayout layout = shown ? sheetLayout(m_project, *shown) : SheetLayout();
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
			const QRectF& dotArea = layout.drawing;
			x0 = std::max(x0, int(std::ceil(dotArea.left())));
			x1 = std::min(x1, int(std::floor(dotArea.right())));
			y0 = std::max(y0, int(std::ceil(dotArea.top())));
			y1 = std::min(y1, int(std::floor(dotArea.bottom())));
		}
		else
			painter.fillRect(visible, m_theme.bg);
		if (gridShown)
		{
			GridWriter direct(painter, m_theme.grid);	// raster images: the same pixels without the cost per call (I-039)
			for (int x = x0; x <= x1; ++x)
				for (int y = y0; y <= y1; ++y)
				{
					const double size = x % 5 == 0 && y % 5 == 0 ? kGridDotMajor : kGridDot;
					const QRectF dot(x - size / 2, y - size / 2, size, size);
					if (!direct.active() || !direct.fill(dot))
						painter.fillRect(dot, m_theme.grid);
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

		// Selection backdrops behind symbols: the box grown by 8 px left and right and 4 px above and below (T-160),
		// rounded; labels and graphics get theirs around their boxes, grown by 4 and 2 px (T-109).
		const auto selected = [this](Id id) { return std::find(m_selection.begin(), m_selection.end(), id) != m_selection.end(); };
		if (!m_selection.empty())
		{
			QColor backdrop = m_theme.sel;
			backdrop.setAlpha(kBackdropAlpha);
			painter.setPen(Qt::NoPen);
			painter.setBrush(backdrop);
			for (const Instance& instance : sheet->instances())
				if (selected(instance.id()))
					painter.drawRoundedRect(partBackdropOf(instanceBounds(m_project, instance, m_standard)), 8 * kPixel, 8 * kPixel);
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
		// The selected part's contact mirror or "/1.3" text and its moved texts (T-133, T-134): the same backdrop and dashed
		// line, so it is clear which part a text belongs to. Texts are drawn only above the text zoom, their links too.
		if (m_textsVisible && m_selection.size() == 1)
		{
			QColor backdrop = m_theme.hl;
			backdrop.setAlpha(kBackdropAlpha);
			QPen dashed(m_theme.hl, kLinkWidth);
			dashed.setDashPattern({ 6 * kPixel / kLinkWidth, 5 * kPixel / kLinkWidth });
			for (const LabelLink& link : labelLinks(m_project, m_block, m_sheet, m_selection, m_standard))
			{
				painter.setPen(Qt::NoPen);
				painter.setBrush(backdrop);
				painter.drawRoundedRect(backdropOf(link.box), 8 * kPixel, 8 * kPixel);
				painter.setBrush(Qt::NoBrush);
				painter.setPen(dashed);
				painter.drawLine(link.line);
			}
		}

		// Layer 4: wires, coloured by the potential of their first point, a bus net's thick (T-081), a logic net's in the
		// style of its signal type (T-233: colour in edit mode, width and pattern always), and junction dots.
		CS_RENDER_PROFILING_NONSCOPED_BLOCK("wires", CS_COLOR_STAGE_2);
		const std::shared_ptr<const BusNets> buses = busNets(m_project, m_block);
		const WireStyles wireStyles = currentWireStyles();
		std::vector<const Wire*> busWiresInView;	// in view; their junction dots are drawn scaled to the bus width
		std::vector<std::pair<const Wire*, QColor>> typedWiresInView;	// edit mode: logic wires, their dots in the type's colour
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
			Stroke stroke = potentials.at(wire.points.front());
			double width = bus ? m_theme.busWidth : kLineWidth;
			if (const auto logic = bus ? buses->logicWires.end() : buses->logicWires.find(wire.id()); logic != buses->logicWires.end())
			{
				const WireStyle& style = wireStyles.of(logic->second);
				width = style.width * kPixel;
				if (!stroke.dashed)	// Z keeps its own dashes
					stroke.dashes = wireDashes(style.pattern);
				if (!m_frame)
				{
					stroke.colour = wireColour(wireStyles, m_theme, logic->second);
					typedWiresInView.emplace_back(&wire, stroke.colour);
				}
			}
			stroked(painter, stroke, m_theme, [&painter, &line]() { painter.drawPolyline(line); }, width);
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
		const auto onWire = [](const QPoint& dot, const Wire& wire) {
			for (std::size_t i = 1; i < wire.points.size(); ++i)
			{
				const QPoint a = wire.points[i - 1];
				const QPoint b = wire.points[i];
				const qint64 cross = qint64(b.x() - a.x()) * (dot.y() - a.y()) - qint64(b.y() - a.y()) * (dot.x() - a.x());
				if (cross == 0 && dot.x() >= std::min(a.x(), b.x()) && dot.x() <= std::max(a.x(), b.x()) && dot.y() >= std::min(a.y(), b.y())
					&& dot.y() <= std::max(a.y(), b.y()))
					return true;
			}
			return false;
		};
		const auto onBus = [&busWiresInView, &onWire](const QPoint& dot) {
			return std::any_of(busWiresInView.begin(), busWiresInView.end(), [&](const Wire* wire) { return onWire(dot, *wire); });
		};
		// On a raster device they are copied from stamps (I-024, drawDotStamps()), the plain and the bus dots apart.
		const double busRadius = std::max(kJunctionRadius, m_theme.busWidth);
		std::vector<StampedDot> plainDots;
		std::vector<StampedDot> busDots;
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
			for (const auto& [wire, typed] : typedWiresInView)	// edit mode: a dot on a logic wire in its type's colour
				if (onWire(*it, *wire))
				{
					colour = typed;
					break;
				}
			(busWiresInView.empty() || !onBus(*it) ? plainDots : busDots).push_back({ centre, colour.rgba() });
		}
		painter.setPen(Qt::NoPen);
		for (const auto& [group, radius] : { std::pair<const std::vector<StampedDot>*, double>(&plainDots, kJunctionRadius),
											 std::pair<const std::vector<StampedDot>*, double>(&busDots, busRadius) })
		{
			if (junctionDotStampsOn.load(std::memory_order_relaxed) && drawDotStamps(painter, DotShape::Disc, 2 * radius, *group))
				continue;
			for (const StampedDot& dot : *group)
			{
				painter.setBrush(QColor::fromRgba(dot.colour));
				painter.drawEllipse(dot.at, radius, radius);
			}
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
		const std::map<Id, ContactDelay> delays = deviceDelays(m_project, m_block);	// timer-driven contacts (T-190)
		for (const Instance& instance : sheet->instances())
		{
			const Definition* definition = m_project.definitionOf(instance);
			const Symbol* symbol = definition ? symbolOf(*definition, m_standard) : nullptr;
			const QRectF box = instanceBounds(m_project, instance, m_standard);
			// A turning group may reach past the box (I-042): the swept reach only for a part near the edge.
			if (!margin.intersects(box.adjusted(-1, -1, 1, 1)) && !margin.intersects(instanceReach(m_project, instance, m_standard).adjusted(-1, -1, 1, 1)))
				continue;
			Symbol delayed;
			symbol = withDelayMark(symbol, definition, instance, delays, delayed);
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
				context.partColour = partColour(definition, &instance);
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
						if (carries((*currents)[k]) && end != start && pin.domain != Keys::kLogic)	// no flow on logic (T-201)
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
				if (currents && k < currents->size() && carries((*currents)[k]) && pins[k].domain != Keys::kLogic)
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
				const Instance* driver = m_block.instance(mirror.driver);
				const ContactDelay delay = driver ? driverDelay(m_project, *driver) : ContactDelay::None;
				painter.setBrush(Qt::NoBrush);
				for (const auto& [box, kind] : mirror.glyphs)
					drawContactGlyph(painter, box, kind, delay);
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
					if (carries(electrical->currents[i]) && onSheet(model->segments[i]) && busWires.count(model->segments[i].wire) == 0
						&& !buses->isLogicWire(model->segments[i].wire))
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
				std::vector<StampedDot> stamped;
				if (flowDotStampsOn.load(std::memory_order_relaxed))
				{
					stamped.reserve(flowDots.size());
					const QRgb colour = m_theme.flow.rgba();
					for (const QPointF& dot : flowDots)
						stamped.push_back({ dot, colour });
				}
				if (!flowDotStampsOn.load(std::memory_order_relaxed) || !drawDotStamps(painter, DotShape::Point, pen.widthF(), stamped))
				{
					painter.setPen(pen);
					painter.drawPoints(flowDots.data(), int(flowDots.size()));
				}
			}
		}
		// Value badges (T-201, D-065 Q6): an int or real logic net shows its value at each driving output on this sheet, in
		// a small box in `logicData` (X in `warn`); none below the text zoom.
		if (model && m_textsVisible && !model->logicNets.empty())
		{
			CS_RENDER_PROFILING_BLOCK("logic badges", CS_COLOR_STAGE_3);
			QFont badgeFont(Theme::fontFamily());
			badgeFont.setPixelSize(int(std::lround(kBadgeSize / kPixel)));
			const QFontMetricsF metrics(badgeFont);
			for (std::size_t n = 0; n < model->logicNets.size() && n < m_frame->logicValues.size(); ++n)
			{
				const RuntimeModel::LogicNet& net = model->logicNets[n];
				if (net.type != Keys::kInt && net.type != Keys::kReal)
					continue;
				const LogicValue& value = m_frame->logicValues[n];
				for (const RuntimeModel::LogicPin& output : net.outputs)
				{
					const RuntimeModel::Component& component = model->components[std::size_t(output.component)];
					if (component.path.size() != m_blockPath.size() + 1 || !std::equal(m_blockPath.begin(), m_blockPath.end(), component.path.begin()))
						continue;
					const Sheet* holder = m_block.sheetOf(component.path.back());
					const Instance* instance = holder && holder->id() == m_sheet ? m_block.instance(component.path.back()) : nullptr;
					const Definition* part = instance ? m_project.definitionOf(*instance) : nullptr;
					if (!part || std::size_t(output.pin) >= component.pins.size())
						continue;
					const Id pinId = component.pins[std::size_t(output.pin)];
					for (const PinDecl& pin : pinsOf(m_project, *part))
					{
						if (pin.id() != pinId)
							continue;
						const QString text = logicValueText(value, 4);
						const double width = metrics.horizontalAdvance(text) * kPixel + 0.3;
						const double height = kBadgeSize + 0.16;
						const QPointF at = QPointF(instance->pinPosition(pin)) + QPointF(0.2, -0.15);
						const QRectF box(at.x(), at.y() - height, width, height);
						if (!margin.intersects(box))
							break;
						const QColor colour = value.isX() || value.isZ() ? m_theme.warn : m_theme.logicData;
						painter.setPen(linePen(colour, kPixel));
						painter.setBrush(m_theme.bg);
						painter.drawRoundedRect(box, 0.12, 0.12);
						painter.setBrush(Qt::NoBrush);
						drawUprightText(painter, fonts, base, box.center(), text, TextAnchor::Center, kBadgeSize, QFont::DemiBold, colour);
						break;
					}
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

	bool StaticLayerCache::Key::sameTexts(const Key& other) const
	{
		return sameContent(other) && texts == other.texts && tags == other.tags && benchSymbols == other.benchSymbols && unbound == other.unbound
			&& blockName == other.blockName;
	}

	bool StaticLayerCache::Key::sameButTransform(const Key& other) const
	{
		return project == other.project && block == other.block && stamp == other.stamp && sheet == other.sheet && gridMm == other.gridMm
			&& theme == other.theme && grid == other.grid && texts == other.texts && pageMode == other.pageMode && pageNumber == other.pageNumber
			&& pageCount == other.pageCount && pixels == other.pixels
			&& devicePixelRatio == other.devicePixelRatio && language == other.language && blockName == other.blockName
			&& properties == other.properties && revisions == other.revisions && tags == other.tags && standard == other.standard
			&& selection == other.selection && benchSymbols == other.benchSymbols && unbound == other.unbound && references == other.references;
	}

	bool StaticLayerCache::Key::operator==(const Key& other) const
	{
		return transform == other.transform && sameButTransform(other);
	}

	namespace
	{
		// The world transform of an image whose top-left is the device pixel `offset` of a view under `transform` at
		// `ratio`: its device pixels are the view's, moved by `offset`.
		QTransform offsetTransform(const QTransform& transform, const QPoint& offset, qreal ratio)
		{
			return offset.isNull() ? transform : transform * QTransform::fromTranslate(-offset.x() / ratio, -offset.y() / ratio);
		}

		// Two device pixels of antialiasing in grid units, the reach baked texts keep (I-018); 0 when the view is not a
		// plain, uniform scale (nothing is baked then).
		double bakeReach(const QTransform& transform, qreal ratio)
		{
			const QTransform device = transform * QTransform::fromScale(ratio, ratio);
			if (device.type() > QTransform::TxScale || device.m11() != device.m22() || device.m11() <= 0)
				return 0;
			return 2.0 / device.m11();
		}

		// Copies the pixels `rect` of `from` (its top-left at the pixel `origin` of `to`) into `to`, both 32-bit.
		void copyPixels(const QImage& from, const QPoint& origin, QImage& to, const QRect& rect)
		{
			const std::size_t bytes = std::size_t(rect.width()) * 4;
			for (int y = rect.top(); y <= rect.bottom(); ++y)
				std::memcpy(to.scanLine(y) + qsizetype(rect.left()) * 4, from.constScanLine(y - origin.y()) + qsizetype(rect.left() - origin.x()) * 4,
							bytes);
		}
	}

	void StaticLayerCache::drawStatic(const SheetRenderer& renderer, const Key& key, QImage& image, const QPoint& offset) const
	{
		CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_2);
		const qreal ratio = key.devicePixelRatio;
		const QTransform transform = offsetTransform(key.transform, offset, ratio);
		const QSizeF logical = QSizeF(image.size()) / ratio;
		image.setDevicePixelRatio(ratio);
		image.fill(Qt::transparent);
		QPainter painter(&image);
		painter.setWorldTransform(transform);
		// The whole image and a pixel more around it, so that the fills cover every pixel of it whatever rounding the
		// inverted transform has: an opaque image blends like painting directly.
		const QTransform inverted = transform.inverted();
		renderer.paintStatic(painter, inverted.mapRect(QRectF(QPointF(-1, -1), logical + QSizeF(2, 2))));
		if (!m_chosen.empty())
			renderer.bakeTexts(painter, *m_texts, m_chosen, inverted.mapRect(QRectF(QPointF(0, 0), logical)), kBakeGrow * m_chosenReach);
		painter.end();
		image.setDevicePixelRatio(1);
	}

	void StaticLayerCache::scroll(const SheetRenderer& renderer, const Key& key, const QPoint& shift)
	{
		CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_2);
		// Move the pixels: the new pixel (x, y) is the old (x - shift.x, y - shift.y).
		const int width = m_image.width();
		const int height = m_image.height();
		const std::size_t bytes = std::size_t(width - std::abs(shift.x())) * 4;
		const qsizetype to = qsizetype(std::max(0, shift.x())) * 4;
		const qsizetype from = qsizetype(std::max(0, -shift.x())) * 4;
		const auto moveRow = [&](int y) { std::memmove(m_image.scanLine(y) + to, m_image.constScanLine(y - shift.y()) + from, bytes); };
		if (shift.y() > 0)
			for (int y = height - 1; y >= shift.y(); --y)
				moveRow(y);
		else
			for (int y = 0; y < height + shift.y(); ++y)
				moveRow(y);

		// The exposed strips and kScrollMargin pixels beside them (drawn close to the old image's edge), each drawn into
		// an image of its own with kScrollMargin pixels more on its inner side, so that none of the copied pixels lies
		// near an edge the whole image does not have.
		const QRect whole(0, 0, width, height);
		std::vector<QRect> strips;
		if (shift.x() > 0)
			strips.emplace_back(0, 0, shift.x() + kScrollMargin, height);
		else if (shift.x() < 0)
			strips.emplace_back(width + shift.x() - kScrollMargin, 0, kScrollMargin - shift.x(), height);
		if (shift.y() > 0)
			strips.emplace_back(0, 0, width, shift.y() + kScrollMargin);
		else if (shift.y() < 0)
			strips.emplace_back(0, height + shift.y() - kScrollMargin, width, kScrollMargin - shift.y());
		for (const QRect& strip : strips)
		{
			const QRect drawn = strip.adjusted(-kScrollMargin, -kScrollMargin, kScrollMargin, kScrollMargin) & whole;
			QImage part(drawn.size(), QImage::Format_ARGB32_Premultiplied);
			drawStatic(renderer, key, part, drawn.topLeft());
			copyPixels(part, drawn.topLeft(), m_image, strip & whole);
		}
	}

	QSize StaticLayerCache::devicePixels(const QPainter& painter, qreal* ratio)
	{
		const QPaintDevice* device = painter.device();
		*ratio = device ? device->devicePixelRatioF() : 1;
		if (!device)
			return QSize();
		// The device in logical pixels: a widget measures itself so, an image or pixmap in device pixels.
		QSizeF logical(device->width(), device->height());
		if (device->devType() == QInternal::Image || device->devType() == QInternal::Pixmap)
			logical /= *ratio;
		return QSize(int(std::lround(logical.width() * *ratio)), int(std::lround(logical.height() * *ratio)));
	}

	void StaticLayerCache::paint(QPainter& painter, const SheetRenderer& renderer, const QRectF& visible)
	{
		CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		const QTransform transform = painter.worldTransform();
		if (!painter.device() || !transform.isInvertible())
		{
			renderer.paint(painter, visible);
			return;
		}
		qreal ratio = 1;
		const QSize pixels = devicePixels(painter, &ratio);
		Key key = keyOf(renderer, transform, pixels, ratio);
		if (m_image.isNull() || !(key == m_key))
			update(renderer, std::move(key));
		// Copied pixel for pixel: the image at ratio 1 under the inverse of the device's ratio is the unscaled blit (an
		// image at a fractional ratio goes through the scaling path and may come out a hair off).
		painter.save();
		painter.setWorldTransform(QTransform::fromScale(1 / ratio, 1 / ratio));
		painter.drawImage(QPointF(0, 0), m_image);
		painter.restore();
		renderer.paintDynamic(painter, visible, &m_baked);
	}

	void StaticLayerCache::prepare(const SheetRenderer& renderer, const QTransform& transform, const QSize& pixels, qreal ratio)
	{
		CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		if (!transform.isInvertible() || pixels.isEmpty())
			return;
		Key key = keyOf(renderer, transform, pixels, ratio);
		if (m_image.isNull() || !(key == m_key))
		{
			m_image = QImage();	// drawn whole, never shifted: the image is the one a paint() at a new scale draws
			update(renderer, std::move(key));
		}
	}

	bool StaticLayerCache::matches(const SheetRenderer& renderer, const QTransform& transform, const QSize& pixels, qreal ratio) const
	{
		return !m_image.isNull() && keyOf(renderer, transform, pixels, ratio) == m_key;
	}

	void StaticLayerCache::adopt(StaticLayerCache& other)
	{
		m_key = std::move(other.m_key);
		m_image = std::move(other.m_image);
		m_baked = std::move(other.m_baked);
		m_occupied = std::move(other.m_occupied);
		m_occupiedKey = std::move(other.m_occupiedKey);
		m_texts = std::move(other.m_texts);
		m_textsKey = std::move(other.m_textsKey);
		m_chosen = std::move(other.m_chosen);
		m_chosenReach = other.m_chosenReach;
		other.clear();
	}

	StaticLayerCache::Key StaticLayerCache::keyOf(const SheetRenderer& renderer, const QTransform& transform, const QSize& pixels, qreal ratio) const
	{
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
				 renderer.m_pageNumber,
				 renderer.m_pageCount,
				 renderer.m_language,
				 transform,
				 pixels,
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
		return key;
	}

	void StaticLayerCache::update(const SheetRenderer& renderer, Key key)
	{
		const QTransform transform = key.transform;
		const qreal ratio = key.devicePixelRatio;
		{
			CS_RENDER_PROFILING_BLOCK("draw static layers", CS_COLOR_STAGE_2);
			// The texts to bake: what they must not touch and the sheet's texts per content, the choice per zoom.
			if (!m_occupied || !key.sameContent(m_occupiedKey))
			{
				m_occupied = renderer.occupancy();
				m_occupiedKey = key;
				m_chosenReach = -1;
			}
			if (!m_texts || !key.sameTexts(m_textsKey))
			{
				m_texts = std::make_shared<const std::vector<SheetRenderer::BakeText>>(renderer.sheetTexts());
				m_textsKey = key;
				m_chosenReach = -1;
			}
			const double reach = bakeReach(transform, ratio);
			if (reach != m_chosenReach)
			{
				m_chosen = reach > 0 ? SheetRenderer::bakeable(*m_texts, *m_occupied, reach) : std::vector<std::size_t>();
				m_chosenReach = reach;
			}

			// A scroll by whole device pixels shifts the image; anything else draws it whole.
			QPoint shift;
			bool scrolled = false;
			if (!m_image.isNull() && m_image.size() == key.pixels && key.sameButTransform(m_key) && transform.type() <= QTransform::TxScale
				&& m_key.transform.type() <= QTransform::TxScale && transform.m11() == m_key.transform.m11() && transform.m22() == m_key.transform.m22())
			{
				const double dx = (transform.dx() - m_key.transform.dx()) * ratio;
				const double dy = (transform.dy() - m_key.transform.dy()) * ratio;
				shift = QPoint(int(std::lround(dx)), int(std::lround(dy)));
				scrolled = std::abs(dx - shift.x()) < 1e-6 && std::abs(dy - shift.y()) < 1e-6 && !shift.isNull()
					&& 2 * std::abs(shift.x()) < key.pixels.width() && 2 * std::abs(shift.y()) < key.pixels.height();
			}
			if (scrolled)
			{
				scroll(renderer, key, shift);
				++m_scrolls;
			}
			else
			{
				if (m_image.size() != key.pixels)
					m_image = QImage(key.pixels, QImage::Format_ARGB32_Premultiplied);
				drawStatic(renderer, key, m_image, QPoint());
				++m_renders;
			}
			// The texts in the image: the chosen ones drawStatic() draws for the whole image.
			m_baked.clear();
			const QRectF area = transform.inverted().mapRect(QRectF(QPointF(0, 0), QSizeF(key.pixels) / ratio));
			const double grow = kBakeGrow * m_chosenReach;
			for (const std::size_t index : m_chosen)
			{
				const SheetRenderer::BakeText& text = (*m_texts)[index];
				if (area.intersects(text.box.adjusted(-grow, -grow, grow, grow)))
					m_baked.insert(text.text.key);
			}
			m_key = std::move(key);
		}
	}

	void warmGlyphs(const SheetRenderer& renderer, const QTransform& transform, const QSize& pixels, qreal ratio, int index, int count)
	{
		CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		if (count <= 0 || index < 0 || index >= count || pixels.isEmpty() || !transform.isInvertible())
			return;
		const int top = int(qint64(pixels.height()) * index / count);
		const int bottom = int(qint64(pixels.height()) * (index + 1) / count);
		if (bottom <= top)
			return;
		// Whole device pixels below the device's top: the glyphs land on the same sub-pixel positions as there.
		QImage image(pixels.width(), bottom - top, QImage::Format_ARGB32_Premultiplied);
		image.setDevicePixelRatio(ratio);
		QPainter painter(&image);
		const QTransform world = transform * QTransform::fromTranslate(0, -top / ratio);
		painter.setWorldTransform(world);
		renderer.paint(painter, world.inverted().mapRect(QRectF(QPointF(0, 0), QSizeF(image.size()) / ratio)));
	}

	void StaticLayerCache::clear()
	{
		m_image = QImage();
		m_key = Key();
		m_baked.clear();
		m_occupied.reset();
		m_occupiedKey = Key();
		m_texts.reset();
		m_textsKey = Key();
		m_chosen.clear();
		m_chosenReach = -1;
	}

	void setFlowDotStampsEnabled(bool on)
	{
		flowDotStampsOn = on;
	}

	void setJunctionDotStampsEnabled(bool on)
	{
		junctionDotStampsOn = on;
	}

	void setDirectGridEnabled(bool on)
	{
		gridDirectOn = on;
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
		const Definition* definition = project.definitionOf(instance);
		// A number parameter may carry an SI prefix (parameterNumberText, T-181).
		const auto parameterText = [](const ParameterValue& value, QString& prefix)
		{
			const double* number = std::get_if<double>(&value);
			return number ? parameterNumberText(*number, prefix) : valueText(value);
		};
		const auto lookup = [&](const QString& name, QString& prefix) -> QString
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
				return parameterText(value->second, prefix);
			if (const ParameterDecl* parameter = definition ? definition->parameter(name) : nullptr)
				return parameterText(parameter->defaultValue, prefix);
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

	QImage renderSheetImage(const Project& project, const Definition& block, Id sheet, const QRectF& area, double pixelsPerGrid, bool pageMode,
							const Frame* frame, const InstancePath& blockPath)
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
		renderer.setFrame(frame, blockPath);
		renderer.paint(painter, area);
		return image;
	}

	QByteArray renderSheetSvg(const Project& project, const Definition& block, Id sheet, const QRectF& area, double pixelsPerGrid, bool pageMode,
							  const Frame* frame, const InstancePath& blockPath)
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
		renderer.setFrame(frame, blockPath);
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
					if (!project.definitionOf(inner))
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
			context.partColour = partColour(&definition, nullptr);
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
