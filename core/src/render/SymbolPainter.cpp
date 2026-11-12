// @file SymbolPainter.cpp
// @brief Draws symbols with their animation values, and upright texts in the schematic font.
#include "SymbolPainter.h"
#include <QPainterPath>
#include <algorithm>
#include <cmath>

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

			QColor colourOf(const Theme& theme, const SymbolValue& value)
			{
				const QString* token = std::get_if<QString>(&value);
				return token ? theme.token(*token) : QColor();
			}

			// The colour of a token value on its way from `previous`; "none" fades as the other colour, transparent.
			QColor blend(const Theme& theme, const AnimatedValue& value)
			{
				QColor to = colourOf(theme, value.value);
				if (value.mix >= 1.0)
					return to;
				QColor from = colourOf(theme, value.previous);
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
						case SymbolRule::Target::Stroke:
						case SymbolRule::Target::Fill:
						{
							// On a group, "" is the drawn value: the shapes keep their own colours.
							const QString* token = std::get_if<QString>(&value->value);
							if (group && value->mix >= 1.0 && token && token->isEmpty())
								break;
							(rule.target == SymbolRule::Target::Stroke ? stroke : fill) = blend(m_theme, *value);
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
						const QColor strokeColour = stroke ? *stroke : inherited.stroke ? *inherited.stroke : m_theme.token(shape.stroke);
						const QColor fillColour = fill ? *fill : inherited.fill ? *inherited.fill : m_theme.token(shape.fill);
						if (shape.type == SymbolShape::Type::Text)
							drawText(shape, mapped, strokeColour);
						else
							drawOutline(shape, mapped, strokeColour, fillColour, dashOffset, !stroke && !inherited.stroke);
					}
					m_painter.setOpacity(previousOpacity);
				}

			private:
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

					// A lead, and a conductor touching one, takes its net's stroke while simulating.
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
								stroked(m_painter, lead, m_theme, [this, &path]() { m_painter.drawPath(path); }, width);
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

				// Upright: a level text stays level; an angled one turns with the part but never reads upside down.
				void drawText(const SymbolShape& shape, const QTransform& transform, const QColor& colour)
				{
					if (!colour.isValid() || shape.text.isEmpty())
						return;
					const QTransform toSheet = m_painter.worldTransform() * m_context.base.inverted();
					const QPointF at = toSheet.map(transform.map(shape.position));
					double angle = 0.0;
					TextAnchor anchor = orientAnchor(shape.anchor, m_context.quarterTurns, m_context.mirrored);
					if (shape.angle != 0.0)
					{
						angle = std::fmod((m_context.mirrored ? -shape.angle : shape.angle) + 90.0 * m_context.quarterTurns, 360.0);
						if (angle < 0)
							angle += 360.0;
						if (angle > 90.0 && angle <= 270.0)
							angle -= 180.0;
						else if (angle > 270.0)
							angle -= 360.0;
						anchor = shape.anchor;
					}
					drawUprightText(m_painter, *m_context.fonts, m_context.base, at, shape.text, anchor,
									shape.size > 0 ? shape.size : kShapeTextSize, shape.bold ? QFont::Bold : QFont::Normal, colour, angle);
				}

				QPainter& m_painter;
				const SymbolContext& m_context;
				const Theme& m_theme;
				std::vector<std::pair<QPointF, Stroke>> m_live;	// the pins, then the ends of every line coloured so far
				std::size_t m_rule = 0;
			};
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

		void drawUprightText(QPainter& painter, Fonts& fonts, const QTransform& base, const QPointF& at, const QString& text,
							 TextAnchor anchor, double size, QFont::Weight weight, const QColor& colour, double angle)
		{
			if (text.isEmpty() || !colour.isValid())
				return;
			// Laid out in web-app pixels and scaled to the grid.
			const int pixels = std::max(1, int(std::lround(size / kPixel)));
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
			painter.scale(kPixel, kPixel);
			painter.setFont(fonts.get(pixels, weight));
			painter.setPen(colour);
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
	}
}
