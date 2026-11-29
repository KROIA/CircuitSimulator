// @file SymbolPainter.cpp
// @brief Draws symbols with their animation values, and upright texts in the schematic font; builds the symbol of a
// block from its appearance; decodes resource images once per content; lays out labels (T-109).
#include "SymbolPainter.h"
#include "model/Keys.h"
#include "render/SheetRenderer.h"
#include <QBrush>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QHash>
#include <QPaintEngine>
#include <QPainterPath>
#include <QSvgRenderer>
#include <QTextLayout>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <optional>
#include <unordered_map>

namespace CircuitSimulator
{
	namespace Painting
	{
		namespace
		{
			// The point of the text box an anchor names, as a direction from the box centre (-1, 0 or 1 per axis).
			QPoint anchorVector(TextAnchor anchor)
			{
				switch (anchor)
				{
				case TextAnchor::Left:
					return { -1, 0 };
				case TextAnchor::Right:
					return { 1, 0 };
				case TextAnchor::Top:
					return { 0, -1 };
				case TextAnchor::Bottom:
					return { 0, 1 };
				case TextAnchor::TopLeft:
					return { -1, -1 };
				case TextAnchor::TopRight:
					return { 1, -1 };
				case TextAnchor::BottomLeft:
					return { -1, 1 };
				case TextAnchor::BottomRight:
					return { 1, 1 };
				case TextAnchor::Center:
					break;
				}
				return { 0, 0 };
			}

			TextAnchor anchorOf(const QPoint& v)
			{
				static const TextAnchor kAnchors[3][3] = { { TextAnchor::TopLeft, TextAnchor::Top, TextAnchor::TopRight },
														   { TextAnchor::Left, TextAnchor::Center, TextAnchor::Right },
														   { TextAnchor::BottomLeft, TextAnchor::Bottom, TextAnchor::BottomRight } };
				return kAnchors[v.y() + 1][v.x() + 1];
			}

			bool same(const QPointF& a, const QPointF& b)
			{
				return std::abs(a.x() - b.x()) < 1e-6 && std::abs(a.y() - b.y()) < 1e-6;
			}

			double numberOf(const SymbolValue& value, double fallback)
			{
				const double* number = std::get_if<double>(&value);
				return number ? *number : fallback;
			}

			QPointF pointOf(const SymbolValue& value, const QPointF& fallback)
			{
				const QPointF* point = std::get_if<QPointF>(&value);
				return point ? *point : fallback;
			}

			bool flagOf(const SymbolValue& value)
			{
				const bool* flag = std::get_if<bool>(&value);
				return !flag || *flag;
			}

			QColor colourOf(const SymbolContext& context, const SymbolValue& value)
			{
				const QString* token = std::get_if<QString>(&value);
				return token ? tokenColour(context, *token) : QColor();
			}

			// The colour of a token value on its way from `previous`; "none" fades as the other colour, transparent.
			QColor blend(const SymbolContext& context, const AnimatedValue& value)
			{
				QColor to = colourOf(context, value.value);
				if (value.mix >= 1.0)
					return to;
				QColor from = colourOf(context, value.previous);
				if (!from.isValid() && !to.isValid())
					return QColor();
				if (!from.isValid())
				{
					from = to;
					from.setAlpha(0);
				}
				if (!to.isValid())
				{
					to = from;
					to.setAlpha(0);
				}
				const double t = value.mix;
				return QColor::fromRgbF(float(from.redF() + (to.redF() - from.redF()) * t), float(from.greenF() + (to.greenF() - from.greenF()) * t),
										float(from.blueF() + (to.blueF() - from.blueF()) * t),
										float(from.alphaF() + (to.alphaF() - from.alphaF()) * t));
			}

			std::size_t ruleCount(const std::vector<SymbolShape>& shapes)
			{
				std::size_t count = 0;
				for (const SymbolShape& shape : shapes)
					count += shape.rules.size() + ruleCount(shape.shapes);
				return count;
			}

			// The outline of a shape in symbol coordinates (arcs and open lines are not filled).
			QPainterPath outline(const SymbolShape& shape)
			{
				QPainterPath path;
				switch (shape.type)
				{
				case SymbolShape::Type::Line:
				case SymbolShape::Type::Polyline:
					if (shape.points.size() < 2)
						break;
					path.moveTo(shape.points.front());
					for (std::size_t i = 1; i < shape.points.size(); ++i)
						path.lineTo(shape.points[i]);
					if (shape.type == SymbolShape::Type::Polyline && shape.closed)
						path.closeSubpath();
					break;
				case SymbolShape::Type::Rect:
					if (shape.points.size() < 2)
						break;
					if (shape.radius > 0)
						path.addRoundedRect(QRectF(shape.points[0], shape.points[1]).normalized(), shape.radius, shape.radius);
					else
						path.addRect(QRectF(shape.points[0], shape.points[1]).normalized());
					break;
				case SymbolShape::Type::Circle:
					path.addEllipse(shape.position, shape.radius, shape.radius);
					break;
				case SymbolShape::Type::Arc:
				{
					// Degrees clockwise on the sheet; Qt counts counter-clockwise.
					const QRectF rect(shape.position - QPointF(shape.radius, shape.radius), QSizeF(2 * shape.radius, 2 * shape.radius));
					path.arcMoveTo(rect, -shape.startAngle);
					path.arcTo(rect, -shape.startAngle, -shape.sweepAngle);
					break;
				}
				case SymbolShape::Type::Text:
				case SymbolShape::Type::Group:
				case SymbolShape::Type::Image:
				case SymbolShape::Type::Unknown:
					break;
				}
				return path;
			}

			bool fillable(const SymbolShape& shape)
			{
				return shape.type == SymbolShape::Type::Rect || shape.type == SymbolShape::Type::Circle
					|| (shape.type == SymbolShape::Type::Polyline && shape.closed);
			}

			// Stroke and fill a group's rules impose on its shapes; invalid = none imposed.
			struct Inherited
			{
				std::optional<QColor> stroke;
				std::optional<QColor> fill;
			};

			// The glow halo of a lit circle (T-163): a radial gradient from the circle's edge (`radius`) out to kGlowReach
			// times it in `colour`, `strength` (0..1) scaling its opacity; `centre` and `radius` in the painter's coordinates.
			void paintGlow(QPainter& painter, const QPointF& centre, double radius, QColor colour, double strength)
			{
				const double reach = radius * kGlowReach;
				QRadialGradient gradient(centre, reach);
				const double edge = radius / reach;
				colour.setAlphaF(float(0.75 * strength));
				gradient.setColorAt(0.0, colour);
				gradient.setColorAt(edge, colour);
				colour.setAlphaF(float(0.3 * strength));
				gradient.setColorAt(edge + (1.0 - edge) * 0.35, colour);
				colour.setAlphaF(0.0f);
				gradient.setColorAt(1.0, colour);
				painter.setPen(Qt::NoPen);
				painter.setBrush(gradient);
				painter.drawEllipse(centre, reach, reach);
				painter.setBrush(Qt::NoBrush);
			}

			std::atomic<bool> glowStampsOn{ true };
			std::atomic<std::size_t> glowStampCount{ 0 };

			// A glow drawn into a transparent image of its own (T-184, I-038): the painter's device transform with the
			// translation less whole device pixels (`transform`), so the image holds exactly the pixels paintGlow() would
			// blend at that place; copied unscaled at `origin` it blends them the same way (the raster engine's
			// source-over is s + d * (1 - alpha(s)) per pixel, s the gradient times its coverage and opacity).
			struct GlowStamp
			{
				QTransform transform;
				QPointF centre;
				double radius = 0;
				QRgb colour = 0;
				double strength = 0;
				double opacity = 0;
				bool antialiased = false;
				QImage image;	// null: seen once, not drawn yet

				bool sameAs(const GlowStamp& other) const
				{
					const QTransform& a = transform;
					const QTransform& b = other.transform;
					return a.m11() == b.m11() && a.m12() == b.m12() && a.m13() == b.m13() && a.m21() == b.m21() && a.m22() == b.m22()
						&& a.m23() == b.m23() && a.m31() == b.m31() && a.m32() == b.m32() && a.m33() == b.m33() && centre == other.centre
						&& radius == other.radius && colour == other.colour && strength == other.strength && opacity == other.opacity
						&& antialiased == other.antialiased;
				}
			};
			// Most recently used kept: room for every lamp of a large view at the few zoom levels a wheel goes through, and
			// at most kGlowStampBytes of images.
			constexpr std::size_t kGlowStamps = 512;
			constexpr qsizetype kGlowStampBytes = 16 * 1024 * 1024;
			constexpr int kMaxGlowStampSide = 256;		// device pixels; larger glows (few on screen) are drawn directly

			// Draws the glow from a GlowStamp on a raster device; false when it should be drawn directly (another device,
			// too large, stamps off). A glow seen the first time is drawn directly and only remembered, so a zoom that
			// changes every glow each frame (animated zoom) pays no image per glow; seen again (a steady view) it gets
			// its image.
			bool drawGlowStamp(QPainter& painter, const QPointF& centre, double radius, const QColor& colour, double strength)
			{
				const QPaintEngine* engine = painter.paintEngine();
				if (!glowStampsOn.load(std::memory_order_relaxed) || !engine || engine->type() != QPaintEngine::Raster)
					return false;
				const double reach = radius * kGlowReach;
				const QTransform device = painter.deviceTransform();
				const QRectF box = device.mapRect(QRectF(centre - QPointF(reach, reach), QSizeF(2 * reach, 2 * reach)));
				// A pixel of room around the antialiased edge.
				const QPoint origin(int(std::floor(box.left())) - 1, int(std::floor(box.top())) - 1);
				const QSize size(int(std::ceil(box.right())) + 1 - origin.x(), int(std::ceil(box.bottom())) + 1 - origin.y());
				if (size.width() <= 0 || size.height() <= 0 || size.width() > kMaxGlowStampSide || size.height() > kMaxGlowStampSide)
					return false;

				GlowStamp key;
				key.transform = device * QTransform::fromTranslate(-origin.x(), -origin.y());
				key.centre = centre;
				key.radius = radius;
				key.colour = colour.rgba();
				key.strength = strength;
				key.opacity = painter.opacity();
				key.antialiased = painter.testRenderHint(QPainter::Antialiasing);

				static std::mutex mutex;
				static std::vector<GlowStamp> cache;	// most recently used first
				static qsizetype bytes = 0;				// of the images in `cache`
				const auto dropLast = [&]()
				{
					bytes -= cache.back().image.sizeInBytes();
					cache.pop_back();
				};
				QImage image;
				{
					const std::lock_guard<std::mutex> lock(mutex);
					auto found = std::find_if(cache.begin(), cache.end(), [&](const GlowStamp& stamp) { return stamp.sameAs(key); });
					if (found == cache.end())
					{
						cache.insert(cache.begin(), std::move(key));
						if (cache.size() > kGlowStamps)
							dropLast();
						return false;
					}
					std::rotate(cache.begin(), found, found + 1);
					GlowStamp& stamp = cache.front();
					if (stamp.image.isNull())
					{
						QImage drawn(size, QImage::Format_ARGB32_Premultiplied);
						drawn.fill(Qt::transparent);
						QPainter onto(&drawn);
						onto.setRenderHint(QPainter::Antialiasing, stamp.antialiased);
						onto.setWorldTransform(stamp.transform);
						onto.setOpacity(stamp.opacity);
						paintGlow(onto, centre, radius, colour, strength);
						onto.end();
						stamp.image = std::move(drawn);
						bytes += stamp.image.sizeInBytes();
						while (bytes > kGlowStampBytes && cache.size() > 1)
							dropLast();
					}
					image = stamp.image;	// shared, so the copy below runs outside the lock
				}
				// Device pixels 1:1: undo the device pixel ratio the painter puts under its world transform.
				painter.save();
				painter.setOpacity(1.0);
				painter.setWorldTransform((painter.worldTransform().inverted() * device).inverted());
				painter.drawImage(origin, image);
				painter.restore();
				++glowStampCount;
				return true;
			}

			class SymbolDrawer
			{
			public:
				SymbolDrawer(QPainter& painter, const SymbolContext& context)
					: m_painter(painter)
					, m_context(context)
					, m_theme(*context.theme)
					, m_live(context.leads)
				{}

				// `transform` maps the shape's coordinates to symbol coordinates (the animated offset, rotation and
				// scale of the groups around it). Geometry is mapped instead of the painter, so line widths and dashes
				// keep their size when a group scales.
				void draw(const SymbolShape& shape, const QTransform& transform, const Inherited& inherited)
				{
					if (shape.type == SymbolShape::Type::Unknown)
						return;

					// The values the rules drive; later rules on the same property win.
					bool visible = true;
					double opacity = 1.0;
					QPointF offset;
					double rotation = 0.0;
					QPointF scale(1, 1);
					double dashOffset = 0.0;
					double glow = 0.0;
					const AnimatedValue* text = nullptr;	// a value text (T-178)
					std::optional<QColor> stroke;
					std::optional<QColor> fill;
					const bool group = shape.type == SymbolShape::Type::Group;
					for (const SymbolRule& rule : shape.rules)
					{
						const AnimatedValue* value = m_context.animation && m_context.path
							? m_context.animation->value(*m_context.path, m_context.instance, m_rule)
							: nullptr;
						++m_rule;
						if (!value)
							continue;
						switch (rule.target)
						{
						case SymbolRule::Target::Visible:
							visible = flagOf(value->value) || (value->mix < 1.0 && flagOf(value->previous));
							break;
						case SymbolRule::Target::Opacity:
							opacity = std::clamp(numberOf(value->value, 1.0), 0.0, 1.0);
							break;
						case SymbolRule::Target::Offset:
							offset = pointOf(value->value, QPointF());
							break;
						case SymbolRule::Target::Rotation:
							rotation = numberOf(value->value, 0.0);
							break;
						case SymbolRule::Target::Scale:
							scale = pointOf(value->value, QPointF(1, 1));
							break;
						case SymbolRule::Target::DashOffset:
							dashOffset = numberOf(value->value, 0.0);
							break;
						case SymbolRule::Target::Glow:
							glow = std::clamp(numberOf(value->value, 0.0), 0.0, 1.0);
							break;
						case SymbolRule::Target::Text:
							text = value;
							break;
						case SymbolRule::Target::Stroke:
						case SymbolRule::Target::Fill:
						{
							// On a group, "" is the drawn value: the shapes keep their own colours.
							const QString* token = std::get_if<QString>(&value->value);
							if (group && value->mix >= 1.0 && token && token->isEmpty())
								break;
							(rule.target == SymbolRule::Target::Stroke ? stroke : fill) = blend(m_context, *value);
							break;
						}
						}
					}
					if (!visible || opacity <= 0.0)
					{
						m_rule += ruleCount(shape.shapes);
						return;
					}

					// Around the group's pivot; a plain shape turns around the symbol origin.
					const QPointF pivot = group ? shape.pivot : QPointF();
					QTransform local;
					local.translate(offset.x(), offset.y());
					local.translate(pivot.x(), pivot.y());
					local.rotate(rotation);
					local.scale(scale.x(), scale.y());
					local.translate(-pivot.x(), -pivot.y());
					const QTransform mapped = local * transform;

					const double previousOpacity = m_painter.opacity();
					m_painter.setOpacity(previousOpacity * opacity);
					if (group)
					{
						Inherited inner = inherited;
						if (stroke)
							inner.stroke = stroke;
						if (fill)
							inner.fill = fill;
						for (const SymbolShape& child : shape.shapes)
							draw(child, mapped, inner);
					}
					else
					{
						const QColor strokeColour = stroke ? *stroke : inherited.stroke ? *inherited.stroke : tokenColour(m_context, shape.stroke);
						const QColor fillColour = fill ? *fill : inherited.fill ? *inherited.fill : tokenColour(m_context, shape.fill);
						if (shape.type == SymbolShape::Type::Text)
						{
							if (m_context.texts)
								drawText(shape, mapped, strokeColour, text);
						}
						else if (shape.type == SymbolShape::Type::Image)
							drawImage(shape, mapped);
						else
						{
							if (glow > 0.0)
								drawGlow(shape, mapped, glow);
							drawOutline(shape, mapped, strokeColour, fillColour, dashOffset, !stroke && !inherited.stroke);
						}
					}
					m_painter.setOpacity(previousOpacity);
				}

			private:
				// A soft halo around a circle (T-163): a radial gradient from the circle's edge out to kGlowReach times
				// its radius in the part colour, `strength` (0..1) scaling its opacity. Other shapes get none.
				void drawGlow(const SymbolShape& shape, const QTransform& transform, double strength)
				{
					if (shape.type != SymbolShape::Type::Circle || shape.radius <= 0.0)
						return;
					const QPointF centre = transform.map(shape.position);
					const double radius = QLineF(centre, transform.map(shape.position + QPointF(shape.radius, 0.0))).length();
					const QColor colour = m_context.partColour.isValid() ? m_context.partColour : m_theme.lamp;
					if (!drawGlowStamp(m_painter, centre, radius, colour, strength))
						paintGlow(m_painter, centre, radius, colour, strength);
				}

				void drawOutline(const SymbolShape& shape, const QTransform& transform, const QColor& strokeColour, const QColor& fillColour,
								 double dashOffset, bool mayConduct)
				{
					const QPainterPath path = transform.map(outline(shape));
					if (path.isEmpty())
						return;
					const double width = shape.width > 0 ? shape.width : kLineWidth;
					if (fillColour.isValid() && fillable(shape))
					{
						m_painter.setPen(Qt::NoPen);
						m_painter.setBrush(fillColour);
						m_painter.drawPath(path);
					}
					m_painter.setBrush(Qt::NoBrush);

					// A lead, and a conductor touching one, takes its net's stroke while simulating (a logic net's thinner, T-201).
					if (mayConduct && !m_live.empty() && shape.stroke == QLatin1String("ink") && shape.dash.empty()
						&& (shape.type == SymbolShape::Type::Line || (shape.type == SymbolShape::Type::Polyline && !shape.closed))
						&& !shape.points.empty())
					{
						const QPointF first = transform.map(shape.points.front());
						const QPointF last = transform.map(shape.points.back());
						for (std::size_t i = 0; i < m_live.size(); ++i)
							if (same(m_live[i].first, first) || same(m_live[i].first, last))
							{
								const Stroke lead = m_live[i].second;
								stroked(m_painter, lead, m_theme, [this, &path]() { m_painter.drawPath(path); }, lead.logic ? kLogicWireScale * width : width);
								m_live.emplace_back(first, lead);
								m_live.emplace_back(last, lead);
								return;
							}
					}

					if (!strokeColour.isValid())
						return;
					QPen pen = linePen(strokeColour, width);
					if (!shape.dash.empty())
					{
						// Grid units to pen widths; an odd list repeats (as in SVG).
						QList<qreal> pattern;
						for (int repeat = shape.dash.size() % 2 == 0 ? 1 : 2; repeat > 0; --repeat)
							for (double length : shape.dash)
								pattern << std::max(length / width, 0.01);
						pen.setCapStyle(Qt::FlatCap);
						pen.setDashPattern(pattern);
						pen.setDashOffset(dashOffset / width);
					}
					m_painter.setPen(pen);
					m_painter.drawPath(path);
				}

				// Upright: a level text stays level; an angled one turns with the part but never reads upside down. A value
				// text (T-178) shows its rule's text, or the no-value dash without one (shownText()).
				void drawText(const SymbolShape& shape, const QTransform& transform, const QColor& colour, const AnimatedValue* value)
				{
					const QString text = shape.rules.empty() ? shape.text : shownText(shape, value);
					if (!colour.isValid() || text.isEmpty())
						return;
					const QTransform toSheet = m_painter.worldTransform() * m_context.base.inverted();
					const QPointF at = toSheet.map(transform.map(shape.position));
					double angle = 0.0;
					TextAnchor anchor = orientAnchor(shape.anchor, m_context.quarterTurns, m_context.mirrored);
					if (shape.angle != 0.0)
					{
						angle = uprightAngle((m_context.mirrored ? -shape.angle : shape.angle) + 90.0 * m_context.quarterTurns);
						anchor = shape.anchor;
					}
					drawUprightText(m_painter, *m_context.fonts, m_context.base, at, text, anchor,
									shape.size > 0 ? shape.size : kShapeTextSize, shape.bold ? QFont::Bold : QFont::Normal, colour, angle);
				}

				// The resource fitted into the corners; a dashed `warn` box with diagonals when it is missing or broken.
				void drawImage(const SymbolShape& shape, const QTransform& transform)
				{
					if (shape.points.size() < 2)
						return;
					const QRectF area = transform.map(QPolygonF({ shape.points[0], shape.points[1] })).boundingRect();
					const Resource* resource = nullptr;
					if (m_context.resources)
						for (const Resource& candidate : *m_context.resources)
							if (candidate.id == shape.resource)
							{
								resource = &candidate;
								break;
							}
					const QImage image = resource ? resourceImage(*resource) : QImage();
					if (!image.isNull())
					{
						drawImageFitted(m_painter, image, area);
						return;
					}
					QPen pen = linePen(m_theme.warn, kPixel);
					pen.setStyle(Qt::DashLine);
					m_painter.setPen(pen);
					m_painter.setBrush(Qt::NoBrush);
					m_painter.drawRect(area);
					m_painter.drawLine(area.topLeft(), area.bottomRight());
					m_painter.drawLine(area.topRight(), area.bottomLeft());
				}

				QPainter& m_painter;
				const SymbolContext& m_context;
				const Theme& m_theme;
				std::vector<std::pair<QPointF, Stroke>> m_live;	// the pins, then the ends of every line coloured so far
				std::size_t m_rule = 0;
			};
		}

		QColor tokenColour(const SymbolContext& context, const QString& token)
		{
			if (token == QLatin1String(kTintToken) || token == QLatin1String(kTintLitToken))
			{
				// The colour laid over the paper (the "fill" token) at the tint's strength, as an opaque colour: it looks
				// like a semi-transparent fill but paints the same into a cached layer as directly.
				const QColor colour = context.partColour.isValid() ? context.partColour : context.theme->lamp;
				const QColor paper = context.theme->token(QStringLiteral("fill"));
				const double alpha = token == QLatin1String(kTintToken) ? kTintAlpha : kTintLitAlpha;
				const auto mix = [alpha](int under, int over) { return int(std::lround(under + (over - under) * alpha)); };
				return paper.isValid() ? QColor(mix(paper.red(), colour.red()), mix(paper.green(), colour.green()), mix(paper.blue(), colour.blue())) : colour;
			}
			return context.theme->token(token);
		}

		QColor partColour(const Definition* definition, const Instance* instance)
		{
			if (!definition)
				return QColor();
			for (const ParameterDecl& parameter : definition->parameters)
			{
				if (parameter.format != kColourFormat)
					continue;
				const ParameterValue* value = &parameter.defaultValue;
				if (instance)
					if (const auto own = instance->parameters.find(parameter.key); own != instance->parameters.end())
						value = &own->second;
				const QString* text = std::get_if<QString>(value);
				return text && isColourValue(*text) ? QColor(*text) : QColor();
			}
			return QColor();
		}

		QPen linePen(const QColor& colour, double width)
		{
			QPen pen(colour, width);
			pen.setCapStyle(Qt::RoundCap);
			pen.setJoinStyle(Qt::RoundJoin);
			return pen;
		}

		const QFont& Fonts::get(int pixelSize, QFont::Weight weight)
		{
			const std::pair<int, int> key(pixelSize, int(weight));
			auto it = m_fonts.find(key);
			if (it == m_fonts.end())
			{
				QFont font(m_family);
				font.setPixelSize(pixelSize);
				font.setWeight(weight);
				it = m_fonts.emplace(key, font).first;
			}
			return it->second;
		}

		TextAnchor orientAnchor(TextAnchor anchor, int quarterTurns, bool mirrored)
		{
			QPoint v = anchorVector(anchor);
			if (mirrored)
				v.setX(-v.x());
			for (int turns = (quarterTurns % 4 + 4) % 4; turns > 0; --turns)
				v = QPoint(-v.y(), v.x());
			return anchorOf(v);
		}

		namespace
		{
			// A text is laid out in web-app pixels (20 per grid) and scaled to the grid; a size between whole pixels (the
			// terminal designations' 0.72, T-189) in fifths of a pixel, so every other text keeps its layout.
			struct TextLayout
			{
				int pixels;		// the font's pixel size
				double unit;	// grid units per layout pixel
			};

			TextLayout textLayout(double size)
			{
				const double exact = size / kPixel;
				const int whole = std::max(1, int(std::lround(exact)));
				if (std::abs(exact - whole) < 1e-6)
					return { whole, kPixel };
				constexpr int kFine = 5;
				return { std::max(1, int(std::lround(exact * kFine))), kPixel / kFine };
			}

			std::atomic<bool> textLayoutCacheOn{ true };

			// A text laid out once (I-039) as QPainter::drawText(QRectF, flags, text) lays it out each time (qt_format_text:
			// one QTextLayout, left aligned, no wrap within 0x01000000 pixels, the painter's resolved font and layout
			// direction), with the numbers drawText() places its one line by. The layout does not depend on the painter's
			// transform, so a zoom reuses it.
			struct LaidOutText
			{
				QFont font;	// the painter's font it was laid out in (resolved against the device)
				std::unique_ptr<QTextLayout> layout;
				qreal width = 0;	// the widest line's natural width
				qreal height = 0;	// the lines' height as drawText() sums it
				qreal advance = 0;	// the line's horizontal advance
				bool single = false;	// one line: drawn from the cache; else by drawText()
			};

			struct LaidOutKey
			{
				QString text;
				int pixels;
				int weight;
				int device;	// QInternal::DeviceType
				int dpiX;
				int dpiY;

				bool operator==(const LaidOutKey& other) const
				{
					return pixels == other.pixels && weight == other.weight && device == other.device && dpiX == other.dpiX && dpiY == other.dpiY
						&& text == other.text;
				}
			};

			struct LaidOutKeyHash
			{
				std::size_t operator()(const LaidOutKey& key) const
				{
					return qHashMulti(0, key.text, key.pixels, key.weight, key.device, key.dpiX, key.dpiY);
				}
			};

			// Per thread (a layout is not shared between threads), never destroyed (no QFont outlives the application);
			// emptied when it grows past kLaidOutSize entries.
			constexpr std::size_t kLaidOutSize = 4096;
			std::unordered_map<LaidOutKey, LaidOutText, LaidOutKeyHash>& laidOutTexts()
			{
				thread_local auto* cache = new std::unordered_map<LaidOutKey, LaidOutText, LaidOutKeyHash>();
				return *cache;
			}

			// The text laid out as qt_format_text() lays it out for `font` (the painter's) in a box `boxHeight` high.
			LaidOutText layOut(const QString& text, const QFont& font, qreal boxHeight)
			{
				LaidOutText laid;
				laid.font = font;
				laid.layout = std::make_unique<QTextLayout>(text, font);
				QTextOption option;
				option.setTextDirection(Qt::LeftToRight);
				option.setAlignment(Qt::AlignLeft);
				laid.layout->setTextOption(option);
				laid.layout->setCacheEnabled(true);
				const QFontMetricsF metrics(font);
				const qreal leading = metrics.leading();
				qreal height = -leading;
				qreal width = 0;
				laid.layout->beginLayout();
				while (true)
				{
					QTextLine line = laid.layout->createLine();
					if (!line.isValid())
						break;
					line.setLineWidth(0x01000000);
					height += leading;
					height = qCeil(height);
					line.setPosition(QPointF(0., height));
					height += line.ascent() + line.descent();
					width = qMax(width, line.naturalTextWidth());
					if (height >= boxHeight)
						break;
				}
				laid.layout->endLayout();
				laid.width = width;
				laid.height = height;
				laid.single = laid.layout->lineCount() == 1;
				if (laid.single)
					laid.advance = laid.layout->lineAt(0).horizontalAdvance();
				return laid;
			}

			// Draws `text` into `box` with `flags` (alignment only) exactly as painter.drawText(box, flags, text) does, from
			// the cache of laid-out texts; false when it cannot (the caller draws it with drawText()): the cache is off, the
			// device is not a raster one, the layout direction is not left to right, the text holds characters drawText()
			// replaces (CR, LF, tab, U+009C), takes more than one line or does not fit the box (drawText() would clip).
			bool drawLaidOut(QPainter& painter, const QRectF& box, int flags, const QString& text, int pixels, QFont::Weight weight)
			{
				if (!textLayoutCacheOn.load(std::memory_order_relaxed))
					return false;
				const QPaintEngine* engine = painter.paintEngine();
				const QPaintDevice* device = painter.device();
				if (!engine || engine->type() != QPaintEngine::Raster || !device || painter.layoutDirection() != Qt::LeftToRight
					|| painter.pen().style() == Qt::NoPen)
					return false;
				for (const QChar c : text)
					if (c == u'\r' || c == u'\n' || c == u'\t' || c == QChar(0x9c))
						return false;
				auto& cache = laidOutTexts();
				const LaidOutKey key{ text, pixels, int(weight), device->devType(), device->logicalDpiX(), device->logicalDpiY() };
				auto found = cache.find(key);
				if (found == cache.end() || !(found->second.font == painter.font()))
				{
					if (cache.size() >= kLaidOutSize)
						cache.clear();
					found = cache.insert_or_assign(key, layOut(text, painter.font(), box.height())).first;
				}
				const LaidOutText& laid = found->second;
				if (!laid.single)
					return false;
				qreal yoff = 0;
				if (flags & Qt::AlignBottom)
					yoff = box.height() - laid.height;
				else if (flags & Qt::AlignVCenter)
					yoff = (box.height() - laid.height) / 2;
				qreal xoff = 0;
				if (flags & Qt::AlignRight)
					xoff = box.width() - laid.width;
				else if (flags & Qt::AlignHCenter)
					xoff = (box.width() - laid.width) / 2;
				if (!box.contains(QRectF(box.x() + xoff, box.y() + yoff, laid.width, laid.height)))
					return false;
				xoff = 0;
				if (flags & Qt::AlignRight)
					xoff = box.width() - laid.advance;
				else if (flags & Qt::AlignHCenter)
					xoff = (box.width() - laid.advance) / 2;
				laid.layout->lineAt(0).draw(&painter, QPointF(box.x() + xoff, box.y() + yoff));
				return true;
			}
		}

		double fieldTextSize(const SymbolText& field)
		{
			if (field.size > 0)
				return field.size;
			return field.text.contains(QLatin1String("{tag}")) ? kTagSize : kLabelSize;
		}

		void drawUprightText(QPainter& painter, Fonts& fonts, const QTransform& base, const QPointF& at, const QString& text,
							 TextAnchor anchor, double size, QFont::Weight weight, const QColor& colour, double angle)
		{
			if (text.isEmpty() || !colour.isValid())
				return;
			const TextLayout layout = textLayout(size);
			const int pixels = layout.pixels;
			const double width = 100.0 * pixels;
			const double height = 4.0 * pixels;
			const QPoint v = anchorVector(anchor);
			const QRectF box(v.x() < 0 ? 0.0 : v.x() > 0 ? -width : -width / 2, v.y() < 0 ? 0.0 : v.y() > 0 ? -height : -height / 2, width, height);
			const int flags = (v.x() < 0 ? Qt::AlignLeft : v.x() > 0 ? Qt::AlignRight : Qt::AlignHCenter)
				| (v.y() < 0 ? Qt::AlignTop : v.y() > 0 ? Qt::AlignBottom : Qt::AlignVCenter);

			painter.save();
			painter.setWorldTransform(base);
			painter.translate(at);
			if (angle != 0.0)
				painter.rotate(angle);
			painter.scale(layout.unit, layout.unit);
			painter.setFont(fonts.get(pixels, weight));
			painter.setPen(colour);
			if (!drawLaidOut(painter, box, flags, text, pixels, weight))
				painter.drawText(box, flags, text);
			painter.restore();
		}

		void drawSymbol(QPainter& painter, const Symbol& symbol, const SymbolContext& context)
		{
			SymbolDrawer drawer(painter, context);
			for (const SymbolShape& shape : symbol.shapes)
				drawer.draw(shape, QTransform(), Inherited());
			painter.setBrush(Qt::NoBrush);
		}

		void drawShape(QPainter& painter, const SymbolShape& shape, const SymbolContext& context)
		{
			SymbolDrawer drawer(painter, context);
			drawer.draw(shape, QTransform(), Inherited());
			painter.setBrush(Qt::NoBrush);
		}

		QPainterPath shapeOutline(const SymbolShape& shape)
		{
			return outline(shape);
		}

		std::vector<SymbolShape> delayMarkShapes(const QPointF& pivot, const QPointF& tip, ContactDelay delay, double scale)
		{
			std::vector<SymbolShape> shapes;
			const double rise = tip.y() - pivot.y();
			if (delay == ContactDelay::None || std::abs(rise) < 1e-9)
				return shapes;
			const auto bladeX = [&](double y) { return pivot.x() + (tip.x() - pivot.x()) * (y - pivot.y()) / rise; };
			const double middle = (pivot.y() + tip.y()) / 2;
			const double half = kDelayMarkGap * scale / 2;
			const double radius = kDelayMarkRadius * scale;
			const double end = bladeX(middle) - kDelayMarkLength * scale;	// where the strokes meet the arc's chord
			const bool onDelay = delay == ContactDelay::OnDelay;
			SymbolShape arc;
			arc.type = SymbolShape::Type::Arc;
			arc.radius = radius;
			// Degrees clockwise on the sheet from +x: on-delay the left half around the strokes' end, off-delay the right
			// half touching it.
			arc.position = QPointF(onDelay ? end : end - radius, middle);
			arc.startAngle = onDelay ? 90.0 : 270.0;
			arc.sweepAngle = 180.0;
			// The strokes run from the blade to the arc.
			const double reach = std::sqrt(radius * radius - half * half);
			const double strokeEnd = onDelay ? end - reach : end - radius + reach;
			for (const double y : { middle - half, middle + half })
			{
				SymbolShape stroke;
				stroke.type = SymbolShape::Type::Line;
				stroke.points = { QPointF(bladeX(y), y), QPointF(strokeEnd, y) };
				shapes.push_back(std::move(stroke));
			}
			shapes.push_back(std::move(arc));
			return shapes;
		}

		Symbol delayedContactSymbol(const Symbol& symbol, ContactDelay delay)
		{
			Symbol delayed = symbol;
			if (delay == ContactDelay::None)
				return delayed;
			SymbolShape* blade = nullptr;
			QPointF tip;
			for (SymbolShape& shape : delayed.shapes)
			{
				if (shape.type != SymbolShape::Type::Group || (blade && blade->pivot.x() <= shape.pivot.x()))
					continue;
				const bool turns = std::any_of(shape.rules.begin(), shape.rules.end(),
											   [](const SymbolRule& rule) { return rule.target == SymbolRule::Target::Rotation; });
				if (!turns)
					continue;
				for (const SymbolShape& child : shape.shapes)
					if (child.type == SymbolShape::Type::Line && child.points.size() == 2
						&& (same(child.points[0], shape.pivot) || same(child.points[1], shape.pivot)))
					{
						blade = &shape;
						tip = same(child.points[0], shape.pivot) ? child.points[1] : child.points[0];
						break;
					}
			}
			if (blade)
				for (SymbolShape& mark : delayMarkShapes(blade->pivot, tip, delay))
					blade->shapes.push_back(std::move(mark));
			return delayed;
		}

		double uprightAngle(double angle)
		{
			double upright = std::fmod(angle, 360.0);
			if (upright < 0)
				upright += 360.0;
			if (upright > 90.0 && upright <= 270.0)
				upright -= 180.0;
			else if (upright > 270.0)
				upright -= 360.0;
			return upright;
		}

		QRectF uprightTextBox(const QPointF& at, const QString& text, TextAnchor anchor, double size, QFont::Weight weight, double angle)
		{
			// Measured in the pixels drawUprightText lays the text out in; kept per text, size and weight (labels are
			// measured every frame).
			const TextLayout layout = textLayout(size);
			const int pixels = layout.pixels;
			QSizeF extent;
			if (qobject_cast<QGuiApplication*>(QCoreApplication::instance()))
			{
				static std::mutex mutex;
				static std::map<QString, QSizeF> measured;
				constexpr std::size_t kMeasuredSize = 4096;
				const QString key = QString::number(pixels) + (layout.unit < kPixel ? QLatin1String("f/") : QLatin1String("/"))
					+ QString::number(int(weight)) + QLatin1Char('/') + text;
				const std::lock_guard<std::mutex> lock(mutex);
				const auto found = measured.find(key);
				if (found != measured.end())
					extent = found->second;
				else
				{
					QFont font(Theme::fontFamily());
					font.setPixelSize(pixels);
					font.setWeight(weight);
					const QFontMetricsF metrics(font);
					extent = QSizeF(metrics.horizontalAdvance(text) * layout.unit, metrics.height() * layout.unit);
					if (measured.size() >= kMeasuredSize)
						measured.clear();
					measured.emplace(key, extent);
				}
			}
			else
				extent = QSizeF(0.6 * size * double(text.size()), 1.2 * size);
			const QPoint v = anchorVector(anchor);
			const double w = extent.width();
			const double h = extent.height();
			const QRectF box(v.x() < 0 ? 0.0 : v.x() > 0 ? -w : -w / 2, v.y() < 0 ? 0.0 : v.y() > 0 ? -h : -h / 2, w, h);
			QTransform transform;
			transform.translate(at.x(), at.y());
			transform.rotate(angle);
			return transform.mapRect(box);
		}

		namespace
		{
			// Label geometry, grid units.
			constexpr double kLabelPad = 0.2;		// the text from the ends of a net label's line and a flag's body
			constexpr double kNetLift = 0.1;		// a net label's text above its line
			constexpr double kFlagHalf = 0.45;		// half the height of a page reference's flag
			constexpr double kFlagTip = 0.45;		// the length of its tip
			constexpr double kArrowLength = 0.4;	// the arrow tip from a page reference's point to its flag (I-017)
			constexpr double kArrowHalf = 0.2;		// half its base
			constexpr double kStub = 0.6;			// a potential's stub
			constexpr double kBarHalf = 0.5;		// half its bar
			constexpr double kUnknownHalf = 0.4;	// half the square of a label of an unknown kind
		}

		LabelLook labelLook(const Label& label)
		{
			static const QPointF kDirections[4] = { { 1, 0 }, { 0, 1 }, { -1, 0 }, { 0, -1 } };
			const int turns = ((label.rotation / 90) % 4 + 4) % 4;
			const QPointF p(label.position);
			const QPointF d = kDirections[turns];			// where the text goes
			const QPointF across(-d.y(), d.x());
			const bool vertical = turns % 2 == 1;
			const QPointF reading = vertical ? QPointF(0, 1) : QPointF(1, 0);	// the text's direction on the sheet
			const QPointF up = vertical ? QPointF(1, 0) : QPointF(0, -1);		// the text's top

			LabelLook look;
			look.angle = vertical ? 90.0 : 0.0;
			look.text = label.kind == Label::Kind::Unknown ? QStringLiteral("?") : label.name;
			const double width = uprightTextBox(QPointF(), look.text, TextAnchor::Left, kLabelTextSize, kLabelWeight).width();
			switch (label.kind)
			{
			case Label::Kind::Net:
			{
				const double length = width + 2 * kLabelPad;
				look.line << p << p + d * length;
				look.textAt = p + d * (length / 2) + up * kNetLift;
				look.anchor = TextAnchor::Bottom;
				break;
			}
			case Label::Kind::PageReference:
			{
				// The arrow tip from the point (the wire end) into the flag, the flag beyond it. The name stays level (I-017):
				// a vertical flag is as wide as the name and as long as its line height.
				look.arrow << p + across * kArrowHalf << p + d * kArrowLength << p - across * kArrowHalf;
				const QPointF base = p + d * kArrowLength;
				double body = width + 2 * kLabelPad;
				double half = kFlagHalf;
				if (vertical)
				{
					const double height = uprightTextBox(QPointF(), look.text, TextAnchor::Left, kLabelTextSize, kLabelWeight).height();
					body = height + kLabelPad;
					half = std::max(kFlagHalf, width / 2 + kLabelPad);
					look.angle = 0.0;
				}
				look.line << base + across * half << base + d * body + across * half << base + d * (body + kFlagTip) << base + d * body - across * half
						  << base - across * half;
				look.closed = true;
				look.textAt = base + d * (body / 2);
				look.anchor = TextAnchor::Center;
				break;
			}
			case Label::Kind::Potential:
				look.line << p << p + d * kStub;
				look.bar = QLineF(p + d * kStub + across * kBarHalf, p + d * kStub - across * kBarHalf);
				look.textAt = p + d * (kStub + kLabelPad);
				look.anchor = QPointF::dotProduct(d, reading) > 0 ? TextAnchor::Left : TextAnchor::Right;
				break;
			case Label::Kind::Unknown:
				look.line << p + QPointF(-kUnknownHalf, -kUnknownHalf) << p + QPointF(kUnknownHalf, -kUnknownHalf) << p + QPointF(kUnknownHalf, kUnknownHalf)
						  << p + QPointF(-kUnknownHalf, kUnknownHalf);
				look.closed = true;
				look.textAt = p;
				look.anchor = TextAnchor::Center;
				look.angle = 0.0;
				break;
			}
			look.bounds = look.line.boundingRect() | QRectF(p, QSizeF(0.001, 0.001));	// a QRectF without size unites as nothing
			if (!look.arrow.isEmpty())
				look.bounds |= look.arrow.boundingRect();
			if (!look.bar.isNull())
				look.bounds |= QRectF(look.bar.p1(), look.bar.p2()).normalized().adjusted(-0.001, -0.001, 0.001, 0.001);
			look.bounds |= uprightTextBox(look.textAt, look.text, look.anchor, kLabelTextSize, kLabelWeight, look.angle);
			return look;
		}

		double labelReach(const Label& label)
		{
			return 2.0 + kStub + kFlagTip + kArrowLength + kLabelTextSize * double(label.name.size());
		}

		QPointF leadEnd(const Symbol& symbol, const QPointF& pin)
		{
			for (const SymbolShape& shape : symbol.shapes)
			{
				if ((shape.type != SymbolShape::Type::Line && shape.type != SymbolShape::Type::Polyline) || shape.points.size() < 2)
					continue;
				if (same(shape.points.front(), pin))
					return shape.points[1];
				if (same(shape.points.back(), pin))
					return shape.points[shape.points.size() - 2];
			}
			return pin;
		}

		QPointF leadDirection(const Symbol& symbol, const QPointF& pin)
		{
			for (const SymbolShape& shape : symbol.shapes)
			{
				if ((shape.type != SymbolShape::Type::Line && shape.type != SymbolShape::Type::Polyline) || shape.points.size() < 2)
					continue;
				QPointF next;
				if (same(shape.points.front(), pin))
					next = shape.points[1];
				else if (same(shape.points.back(), pin))
					next = shape.points[shape.points.size() - 2];
				else
					continue;
				const QPointF d = next - pin;
				const double length = std::hypot(d.x(), d.y());
				if (length > 1e-9)
					return d / length;
			}
			const QPointF d = symbol.bounds.center() - pin;
			if (std::abs(d.x()) > std::abs(d.y()))
				return QPointF(d.x() > 0 ? 1 : -1, 0);
			return QPointF(0, d.y() < 0 ? -1 : 1);
		}

		bool tagLeftOfContact(const Definition& definition, const Symbol& symbol)
		{
			if (definition.behaviour != Keys::kContact && definition.behaviour != Keys::kSelector)
				return false;
			return std::any_of(symbol.texts.begin(), symbol.texts.end(), [](const SymbolText& field) {
				return field.anchor == TextAnchor::Right && field.text.contains(QLatin1String("{tag}"));
			});
		}
		namespace
		{
			constexpr double kNameInset = 0.25;	// a port name from the body edge
			constexpr double kImageMargin = 0.5;	// the image from the body edge
			constexpr double kTitleStrip = 0.75;	// height of the title above the image
			constexpr int kSvgPixels = 512;		// an SVG image is rendered to this long side

			SymbolShape textShape(const QString& text, const QPointF& at, TextAnchor anchor, double size, bool bold)
			{
				SymbolShape shape;
				shape.type = SymbolShape::Type::Text;
				shape.text = text;
				shape.position = at;
				shape.anchor = anchor;
				shape.size = size;
				shape.bold = bold;
				shape.stroke = QStringLiteral("label");
				return shape;
			}

			// The top of the title: below the names of top pins.
			double titleTop(bool topPins)
			{
				return topPins ? kNameInset + kPinNameSize + 0.15 : kNameInset;
			}

			bool isSvg(const Resource& resource)
			{
				return resource.type.contains(QLatin1String("svg")) || resource.id.endsWith(QLatin1String(".svg"), Qt::CaseInsensitive);
			}

			QImage decoded(const Resource& resource)
			{
				if (isSvg(resource))
				{
					QSvgRenderer svg(resource.data);
					if (!svg.isValid() || svg.defaultSize().isEmpty())
						return QImage();
					const QSize size = svg.defaultSize().scaled(kSvgPixels, kSvgPixels, Qt::KeepAspectRatio);
					QImage image(size, QImage::Format_ARGB32_Premultiplied);
					image.fill(Qt::transparent);
					QPainter painter(&image);
					svg.render(&painter);
					painter.end();
					return image;
				}
				return QImage::fromData(resource.data);
			}
		}

		namespace
		{
			// The height of a block title's centre (I-030): the middle of the body when the title clears the names of
			// the pins there, else the height nearest to the middle where it clears the names of the left and right pins
			// and stays between the names along the top and bottom edges; the middle when there is none.
			double titleCentre(const std::vector<PinDecl>& pins, double w, double h, const QString& title)
			{
				constexpr double kGap = 0.05;	// the title clear of the names, not touching them
				const double half = uprightTextBox(QPointF(), title, TextAnchor::Center, kLabelSize, QFont::Bold).height() / 2 + kGap;
				std::vector<std::pair<double, double>> blocked;	// open ranges of centres where the title meets a side name
				double top = 0;
				double bottom = 0;
				for (const PinDecl& pin : pins)
				{
					if (pin.name.isEmpty())
						continue;
					const double name = uprightTextBox(QPointF(), pin.name, TextAnchor::Center, kPinNameSize, QFont::Normal).height();
					const double y = pin.position.y();
					if (pin.position.x() < 0 || pin.position.x() > w)
						blocked.push_back({ y - name / 2 - half, y + name / 2 + half });
					else if (pin.position.y() < 0)
						top = std::max(top, kNameInset + name);
					else
						bottom = std::max(bottom, kNameInset + name);
				}
				const double low = top + half;
				const double high = h - bottom - half;
				std::vector<double> candidates{ h / 2 };
				for (const auto& [from, to] : blocked)
				{
					candidates.push_back(from);
					candidates.push_back(to);
				}
				candidates.push_back(low);
				candidates.push_back(high);
				std::optional<double> best;
				for (const double y : candidates)
				{
					if (y < low - 1e-9 || y > high + 1e-9)
						continue;
					if (std::any_of(blocked.begin(), blocked.end(), [y](const auto& range) { return y > range.first + 1e-9 && y < range.second - 1e-9; }))
						continue;
					if (!best || std::abs(y - h / 2) < std::abs(*best - h / 2) - 1e-9)
						best = y;
				}
				return best.value_or(h / 2);
			}
		}

		Symbol blockSymbol(const Definition& block, const std::vector<PinDecl>& pins, const QSize& size, const QString& language)
		{
			const double w = size.width();
			const double h = size.height();
			Symbol symbol;
			symbol.bounds = QRectF(0, 0, w, h);

			SymbolShape body;
			body.type = SymbolShape::Type::Rect;
			body.points = { QPointF(0, 0), QPointF(w, h) };
			body.fill = QStringLiteral("fill");
			symbol.shapes.push_back(body);

			bool topPins = false;
			for (const PinDecl& pin : pins)
			{
				const QPointF at(pin.position);
				QPointF edge = at;
				QPointF name = at;
				TextAnchor anchor = TextAnchor::Center;
				if (at.x() < 0)
				{
					edge.setX(0);
					name.setX(kNameInset);
					anchor = TextAnchor::Left;
				}
				else if (at.x() > w)
				{
					edge.setX(w);
					name.setX(w - kNameInset);
					anchor = TextAnchor::Right;
				}
				else if (at.y() < 0)
				{
					edge.setY(0);
					name.setY(kNameInset);
					anchor = TextAnchor::Top;
					topPins = true;
				}
				else
				{
					edge.setY(h);
					name.setY(h - kNameInset);
					anchor = TextAnchor::Bottom;
				}
				SymbolShape lead;
				lead.type = SymbolShape::Type::Line;
				lead.points = { at, edge };
				symbol.shapes.push_back(lead);
				symbol.shapes.push_back(textShape(pin.name, name, anchor, kPinNameSize, false));
			}

			QString title = localized(block.appearance.title, language);
			if (title.isEmpty())
				title = localized(block.name, language);
			if (block.appearance.image.isEmpty())
				symbol.shapes.push_back(textShape(title, QPointF(w / 2, titleCentre(pins, w, h, title)), TextAnchor::Center, kLabelSize, true));
			else
				symbol.shapes.push_back(textShape(title, QPointF(w / 2, titleTop(topPins)), TextAnchor::Top, kLabelSize, true));

			SymbolText tag;
			tag.key = QStringLiteral("tag");
			tag.text = QStringLiteral("{tag}");
			tag.position = QPointF(-kNameInset, -kNameInset);
			tag.anchor = TextAnchor::BottomRight;
			symbol.texts.push_back(tag);
			return symbol;
		}

		bool isFanOut(const Definition& definition)
		{
			return definition.kind() == Definition::Kind::Part && definition.behaviour == Keys::kFanOut;
		}

		Symbol fanOutSymbol(const std::vector<PinDecl>& pins, double busWidth)
		{
			constexpr double kBarOverhang = 0.4;	// the bar past the outermost pin rows
			constexpr double kNameLift = 0.12;		// a member name above its stub
			double top = 0;
			double bottom = 0;
			for (const PinDecl& pin : pins)
			{
				top = std::min(top, double(pin.position.y()));
				bottom = std::max(bottom, double(pin.position.y()));
			}
			top -= kBarOverhang;
			bottom += kBarOverhang;

			Symbol symbol;
			symbol.bounds = QRectF(QPointF(-1, top), QPointF(1, bottom));
			SymbolShape bar;
			bar.type = SymbolShape::Type::Line;
			bar.points = { QPointF(0, top), QPointF(0, bottom) };
			bar.width = busWidth;
			symbol.shapes.push_back(bar);
			for (const PinDecl& pin : pins)
			{
				const QPointF at(pin.position);
				SymbolShape lead;
				lead.type = SymbolShape::Type::Line;
				lead.points = { at, QPointF(0, at.y()) };
				if (!pin.busType.isEmpty())
				{
					lead.width = busWidth;
					symbol.shapes.push_back(lead);
					continue;
				}
				symbol.shapes.push_back(lead);
				symbol.shapes.push_back(textShape(pin.name, QPointF(at.x() / 2, at.y() - kNameLift), TextAnchor::Bottom, kPinNameSize, false));
			}

			SymbolText tag;
			tag.key = QStringLiteral("tag");
			tag.text = QStringLiteral("{tag}");
			tag.position = QPointF(0, top - kNameLift);
			tag.anchor = TextAnchor::Bottom;
			symbol.texts.push_back(tag);
			return symbol;
		}

		QRectF blockImageArea(const std::vector<PinDecl>& pins, const QSize& size)
		{
			const bool topPins = std::any_of(pins.begin(), pins.end(), [](const PinDecl& pin) { return pin.position.y() < 0; });
			const double top = titleTop(topPins) + kTitleStrip;
			const QRectF area(kImageMargin, top, size.width() - 2 * kImageMargin, size.height() - top - kImageMargin);
			return area.isValid() ? area : QRectF();
		}

		QImage blockImage(const Definition& block)
		{
			if (block.appearance.image.isEmpty())
				return QImage();
			const auto found = std::find_if(block.resources.begin(), block.resources.end(),
											[&block](const Resource& resource) { return resource.id == block.appearance.image; });
			if (found == block.resources.end())
				return QImage();
			return resourceImage(*found);
		}

		void drawImageFitted(QPainter& painter, const QImage& image, const QRectF& area)
		{
			if (image.isNull() || area.isEmpty())
				return;
			QSizeF size = QSizeF(image.size()).scaled(area.size(), Qt::KeepAspectRatio);
			const QRectF target(area.center() - QPointF(size.width() / 2, size.height() / 2), size);
			painter.save();
			painter.setRenderHint(QPainter::SmoothPixmapTransform);
			painter.drawImage(target, image);
			painter.restore();
		}
	}

	namespace
	{
		std::atomic<std::size_t> g_decodedImages{ 0 };
	}

	QImage resourceImage(const Resource& resource)
	{
		if (resource.data.isEmpty())
			return QImage();
		// The cache holds a copy of each decoded data, so a shared buffer it holds is never freed or written while
		// cached: the same address and size means the same bytes, without hashing. Another buffer is looked up by its
		// hash and compared byte for byte (an undo or a paste can copy the bytes).
		struct Entry
		{
			QByteArray data;
			size_t hash = 0;
			bool svg = false;
			QImage image;
		};
		constexpr std::size_t kCacheSize = 32;
		static std::mutex mutex;
		static std::vector<Entry> cache;	// most recently used first
		const bool svg = Painting::isSvg(resource);
		const std::lock_guard<std::mutex> lock(mutex);
		auto hit = std::find_if(cache.begin(), cache.end(), [&](const Entry& entry) {
			return entry.svg == svg && entry.data.size() == resource.data.size() && entry.data.constData() == resource.data.constData();
		});
		const size_t hash = hit == cache.end() ? qHash(resource.data) : hit->hash;
		if (hit == cache.end())
			hit = std::find_if(cache.begin(), cache.end(), [&](const Entry& entry) {
				return entry.svg == svg && entry.hash == hash && entry.data.size() == resource.data.size() && entry.data == resource.data;
			});
		if (hit != cache.end())
		{
			std::rotate(cache.begin(), hit, hit + 1);
			return cache.front().image;
		}
		++g_decodedImages;
		cache.insert(cache.begin(), Entry{ resource.data, hash, svg, Painting::decoded(resource) });
		if (cache.size() > kCacheSize)
			cache.pop_back();
		return cache.front().image;
	}

	std::size_t decodedImageCount()
	{
		return g_decodedImages.load();
	}

	void setGlowStampsEnabled(bool on)
	{
		Painting::glowStampsOn = on;
	}

	std::size_t glowStampsDrawn()
	{
		return Painting::glowStampCount.load();
	}

	void setTextLayoutCacheEnabled(bool on)
	{
		Painting::textLayoutCacheOn = on;
	}
}
