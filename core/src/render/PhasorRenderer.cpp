// @file PhasorRenderer.cpp
// @brief PhasorRenderer: the phasors of a part or net from a frame, the polar diagram with its table, and the SVG and
// PNG exports (T-177).
#include "render/PhasorRenderer.h"
#include "model/Keys.h"
#include "simulation/Measurements.h"
#include "simulation/Runtime.h"
#include <QBuffer>
#include <QFileInfo>
#include <QFont>
#include <QFontMetricsF>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>
#include <QSvgGenerator>
#include <algorithm>
#include <cmath>

namespace CircuitSimulator
{
	namespace
	{
		using Complex = std::complex<double>;

		constexpr int kFontPixels = 12;
		constexpr double kPi = 3.14159265358979323846;
		constexpr double kMargin = 10.0;		// px around the diagram and the table
		constexpr double kLabelRoom = 26.0;		// px outside the outer circle for the angle labels
		constexpr double kHeadLength = 10.0;	// px, an arrow head
		constexpr double kHeadAngle = 0.42;		// rad, half the opening of an arrow head
		constexpr double kSampleWidth = 26.0;	// px, the line sample of a table row
		constexpr double kGap = 14.0;			// px between table columns
		constexpr double kMinDiagram = 140.0;	// px the diagram keeps above a table that does not fit (I-045)
		constexpr int kSvgUnitsPerInch = 96;

		QFont diagramFont(bool bold = false)
		{
			QFont font(Theme::fontFamily());
			font.setPixelSize(kFontPixels);
			font.setBold(bold);
			return font;
		}

		QColor phasorColour(const Theme& theme, int index)
		{
			const QColor colours[] = { theme.l1, theme.l2, theme.l3, theme.n, theme.hl, theme.plus, theme.m, theme.peG };
			const int count = int(sizeof(colours) / sizeof(colours[0]));
			return colours[((index % count) + count) % count];
		}

		QPen phasorPen(const Theme& theme, const Phasor& phasor)
		{
			QPen pen(phasorColour(theme, phasor.colour), 2.0);
			pen.setCapStyle(Qt::FlatCap);
			if (phasor.kind == Phasor::Kind::Current)
				pen.setStyle(Qt::DashLine);
			return pen;
		}

		// The instance path of a component without its own id (the block it sits in) and that id.
		SignalRef pinRef(const RuntimeModel::Component& part, std::size_t pin, SignalRef::Kind kind)
		{
			SignalRef ref;
			ref.kind = kind;
			if (!part.path.empty())
			{
				ref.path.assign(part.path.begin(), part.path.end() - 1);
				ref.instance = part.path.back();
			}
			ref.pin = pin < part.pins.size() ? part.pins[pin] : 0;
			return ref;
		}

		// "M1.U" / "M1.U.i"; "#17.2" (and ".i") for a pin without a designation.
		QString pinName(const Project& project, const QUuid& root, const RuntimeModel::Component& part, std::size_t pin, bool current)
		{
			const SignalRef ref = pinRef(part, pin, current ? SignalRef::Kind::Current : SignalRef::Kind::Potential);
			QString text = signalToText(project, root, ref);
			if (text.isEmpty())
			{
				text = QStringLiteral("#%1.%2").arg(ref.instance).arg(pin + 1);
				if (current)
					text += QStringLiteral(".i");
			}
			return text;
		}

		// "M1", "A1/K2"; "#17" without a tag.
		QString partName(const Project& project, const QUuid& root, const RuntimeModel::Component& part)
		{
			SignalRef ref = pinRef(part, 0, SignalRef::Kind::Measure);
			ref.pin = 0;
			ref.name = MeasureNames::kI;
			const QString text = signalToText(project, root, ref);
			if (text.endsWith(QStringLiteral(".i")))
				return text.left(text.size() - 2);
			return QStringLiteral("#%1").arg(ref.instance);
		}

		bool labelled(const ElectricalSolution& solution, int node, QLatin1String label)
		{
			return node >= 0 && std::size_t(node) < solution.labels.size() && solution.labels[std::size_t(node)] == label;
		}

		void drawArrow(QPainter& painter, const QPointF& from, const QPointF& to, bool filled)
		{
			const QPointF along = to - from;
			const double length = std::hypot(along.x(), along.y());
			if (length < 1.0)
				return;
			const double angle = std::atan2(along.y(), along.x());
			const double head = std::min(kHeadLength, length * 0.5);
			const QPointF left = to - QPointF(std::cos(angle - kHeadAngle), std::sin(angle - kHeadAngle)) * head;
			const QPointF right = to - QPointF(std::cos(angle + kHeadAngle), std::sin(angle + kHeadAngle)) * head;
			// The shaft ends at the head's base, so a thick line does not poke through the tip.
			const QPointF base = to - QPointF(std::cos(angle), std::sin(angle)) * (filled ? head * 0.8 : 0.0);
			painter.drawLine(from, base);
			QPen solid = painter.pen();
			solid.setStyle(Qt::SolidLine);
			solid.setJoinStyle(Qt::MiterJoin);
			painter.save();
			painter.setPen(solid);
			if (filled)
			{
				painter.setBrush(solid.color());
				const QPointF head3[] = { to, left, right };
				painter.drawPolygon(head3, 3);
			}
			else
			{
				const QPointF lines[] = { left, to, right };
				painter.drawPolyline(lines, 3);
			}
			painter.restore();
		}
	}

	PhasorRenderer::PhasorRenderer(Theme::Kind theme)
		: m_kind(theme)
	{}

	void PhasorRenderer::setTheme(Theme::Kind theme)
	{
		m_kind = theme;
	}

	void PhasorRenderer::clear()
	{
		m_phasors.clear();
		m_model.reset();
		m_mode = Mode::None;
		m_title.clear();
		m_shownCount = 0;
		m_scaleU = 0;
		m_scaleI = 0;
		m_againstN = false;
		m_onNet.clear();
		m_netNode = -1;
	}

	bool PhasorRenderer::netChanged(const Frame& frame) const
	{
		const ElectricalSolution* solution = frame.electrical.get();
		if (m_mode != Mode::Net || !m_model || frame.model != m_model || !solution || solution->nets.size() != m_onNet.size()
			|| m_netNode < 0 || std::size_t(m_netNode) >= m_onNet.size())
			return false;
		const int net = solution->nets[std::size_t(m_netNode)];
		for (std::size_t n = 0; n < m_onNet.size(); ++n)
			if ((solution->nets[n] == net) != (m_onNet[n] != 0))
				return true;
		return false;
	}

	void PhasorRenderer::addCurrent(const Project& project, const QUuid& root, int component, int pin, int colour)
	{
		Phasor phasor;
		phasor.kind = Phasor::Kind::Current;
		phasor.component = component;
		phasor.pin = pin;
		phasor.colour = colour;
		phasor.name = pinName(project, root, m_model->components[std::size_t(component)], std::size_t(pin), true);
		m_phasors.push_back(std::move(phasor));
	}

	bool PhasorRenderer::selectPart(const Frame& frame, const Project& project, const QUuid& root, const InstancePath& part)
	{
		clear();
		const int component = frame.model ? frame.model->component(part) : -1;
		if (component < 0)
			return false;
		m_model = frame.model;
		m_mode = Mode::Part;
		const RuntimeModel::Component& found = m_model->components[std::size_t(component)];
		const std::size_t pins = std::min(found.pins.size(), found.nodes.size());
		m_title = partName(project, root, found);
		for (std::size_t k = 0; k < pins; ++k)
		{
			Phasor voltage;
			voltage.kind = Phasor::Kind::Voltage;
			voltage.node = found.nodes[k];
			voltage.colour = int(k);
			voltage.name = pinName(project, root, found, k, false);
			m_phasors.push_back(std::move(voltage));
		}
		for (std::size_t k = 0; k < pins; ++k)
			addCurrent(project, root, component, int(k), int(k));
		update(frame);
		return true;
	}

	bool PhasorRenderer::selectNet(const Frame& frame, const Project& project, const QUuid& root, int node)
	{
		clear();
		if (!frame.model || node < 0 || std::size_t(node) >= frame.model->nodes.size())
			return false;
		m_model = frame.model;
		m_mode = Mode::Net;
		const RuntimeModel& model = *m_model;
		// The ideal net of the solve (I-045): wires, labels, ports and closed contacts; before the first solve the points
		// joined to `node` by wire segments.
		std::vector<char> onNet(model.nodes.size(), 0);
		onNet[std::size_t(node)] = 1;
		const ElectricalSolution* solution = frame.electrical.get();
		if (solution && solution->nets.size() == model.nodes.size())
		{
			for (std::size_t n = 0; n < onNet.size(); ++n)
				onNet[n] = solution->nets[n] == solution->nets[std::size_t(node)] ? 1 : 0;
		}
		else
		{
			for (bool grew = true; grew;)
			{
				grew = false;
				for (const RuntimeModel::WireSegment& segment : model.segments)
				{
					if (segment.a < 0 || segment.b < 0 || std::size_t(segment.a) >= onNet.size() || std::size_t(segment.b) >= onNet.size())
						continue;
					if (onNet[std::size_t(segment.a)] != onNet[std::size_t(segment.b)])
					{
						onNet[std::size_t(segment.a)] = onNet[std::size_t(segment.b)] = 1;
						grew = true;
					}
				}
			}
		}
		m_netNode = node;
		m_onNet = onNet;
		Phasor potential;
		potential.kind = Phasor::Kind::Voltage;
		potential.node = node;
		potential.colour = 0;
		m_phasors.push_back(potential);
		int colour = 1;
		for (std::size_t c = 0; c < model.components.size(); ++c)
		{
			const RuntimeModel::Component& part = model.components[c];
			for (std::size_t k = 0; k < std::min(part.pins.size(), part.nodes.size()); ++k)
			{
				const int at = part.nodes[k];
				if (at < 0 || std::size_t(at) >= onNet.size() || !onNet[std::size_t(at)])
					continue;
				if (m_phasors.front().name.isEmpty())
					m_phasors.front().name = pinName(project, root, part, k, false);
				addCurrent(project, root, int(c), int(k), colour++);
			}
		}
		if (m_phasors.front().name.isEmpty())
			m_phasors.front().name = tr("Net");
		m_title = tr("Net %1").arg(m_phasors.front().name);
		update(frame);
		return true;
	}

	void PhasorRenderer::update(const Frame& frame)
	{
		CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_2);
		m_shownCount = 0;
		m_scaleU = 0;
		m_scaleI = 0;
		m_againstN = false;
		const ElectricalSolution* solution = frame.electrical.get();
		if (!solution || !m_model || frame.model != m_model)
		{
			for (Phasor& phasor : m_phasors)
				phasor.shown = false;
			return;
		}
		const std::vector<NetworkSolver::Value>& nodes = solution->nodes;
		const auto acAt = [&nodes](int node) {
			return node >= 0 && std::size_t(node) < nodes.size() ? nodes[std::size_t(node)].ac : Complex();
		};

		// L1 of the first AC source at 0 degrees.
		Complex turn(1, 0);
		bool turned = false;
		for (const RuntimeModel::Component& part : m_model->components)
		{
			if (part.behaviour != Keys::kSource)
				continue;
			// A signal source of L2 or L3 is already at its own angle (T-219): only its L1 may set the turn.
			const auto kind = part.parameters.find(Keys::kKind);
			const auto potential = part.parameters.find(Keys::kPotential);
			if (kind != part.parameters.end() && kind->second == LiteralValue(Keys::kPoint)
				&& (potential == part.parameters.end() || potential->second != LiteralValue(Keys::kPotentialL1)))
				continue;
			for (const int node : part.nodes)
			{
				const Complex value = acAt(node);
				if (std::abs(value) > kAbsoluteFloor)
				{
					turn = std::conj(value) / std::abs(value);
					turned = true;
					break;
				}
			}
			if (turned)
				break;
		}

		// A part's voltages against N: its own N pin, else the first node labelled N.
		int neutral = -1;
		if (m_mode == Mode::Part)
		{
			for (const Phasor& phasor : m_phasors)
				if (phasor.kind == Phasor::Kind::Voltage && labelled(*solution, phasor.node, QLatin1String("N")))
				{
					neutral = phasor.node;
					break;
				}
			for (std::size_t n = 0; neutral < 0 && n < solution->labels.size() && n < nodes.size(); ++n)
				if (solution->labels[n] == QLatin1String("N"))
					neutral = int(n);
		}
		m_againstN = neutral >= 0;
		const Complex neutralValue = acAt(neutral);

		double largestU = 0;
		double largestI = 0;
		for (Phasor& phasor : m_phasors)
		{
			Complex value;
			bool possible = true;
			if (phasor.kind == Phasor::Kind::Voltage)
			{
				if (m_mode == Mode::Part)
				{
					possible = phasor.node != neutral && !labelled(*solution, phasor.node, QLatin1String("PE"));
					value = acAt(phasor.node) - neutralValue;
				}
				else
					value = acAt(phasor.node);
			}
			else if (phasor.component >= 0 && std::size_t(phasor.component) < solution->pinCurrents.size()
					 && phasor.pin >= 0 && std::size_t(phasor.pin) < solution->pinCurrents[std::size_t(phasor.component)].size())
				value = solution->pinCurrents[std::size_t(phasor.component)][std::size_t(phasor.pin)].ac;
			phasor.value = value * turn;
			const double size = std::abs(value);
			phasor.shown = possible && size > kAbsoluteFloor;
			double& largest = phasor.kind == Phasor::Kind::Voltage ? largestU : largestI;
			if (phasor.shown)
				largest = std::max(largest, size);
		}
		for (Phasor& phasor : m_phasors)
		{
			if (!phasor.shown)
				continue;
			const double largest = phasor.kind == Phasor::Kind::Voltage ? largestU : largestI;
			phasor.shown = std::abs(phasor.value) >= kRelativeFloor * largest;
			if (phasor.shown)
				++m_shownCount;
		}
		m_scaleU = largestU > 0 ? niceScale(largestU) : 0;
		m_scaleI = largestI > 0 ? niceScale(largestI) : 0;
	}

	int PhasorRenderer::shownCount(Phasor::Kind kind) const
	{
		return int(std::count_if(m_phasors.begin(), m_phasors.end(), [kind](const Phasor& phasor) { return phasor.shown && phasor.kind == kind; }));
	}

	double PhasorRenderer::niceScale(double largest)
	{
		if (!(largest > 0) || !std::isfinite(largest))
			return 1.0;
		const double base = std::pow(10.0, std::floor(std::log10(largest)));
		for (const double step : { 1.0, 2.0, 5.0, 10.0 })
			if (step * base >= largest * (1 - 1e-12))
				return step * base;
		return 10.0 * base;
	}

	double PhasorRenderer::degrees(std::complex<double> value)
	{
		if (value == Complex())
			return 0.0;
		double angle = std::arg(value) * 180.0 / kPi;
		if (angle <= -180.0)
			angle += 360.0;
		return angle;
	}

	QString PhasorRenderer::magnitudeText(const Phasor& phasor)
	{
		return measurementText(std::abs(phasor.value), phasor.kind == Phasor::Kind::Voltage ? QStringLiteral("V") : QStringLiteral("A"));
	}

	QString PhasorRenderer::angleText(const Phasor& phasor)
	{
		const double angle = degrees(phasor.value);
		return QLocale().toString(std::abs(angle) < 0.05 ? 0.0 : angle, 'f', 1) + QChar(0x00B0);
	}

	void PhasorRenderer::paint(QPainter& painter, const QSizeF& size) const
	{
		CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		const Theme& theme = Theme::get(m_kind);
		painter.save();
		painter.setRenderHint(QPainter::Antialiasing, true);
		painter.fillRect(QRectF(QPointF(0, 0), size), theme.bg);
		const QFont font = diagramFont();
		const QFont bold = diagramFont(true);
		const QFontMetricsF metrics(font);
		double line = metrics.height() + 6;

		if (!hasValues())
		{
			// The empty state.
			const QRectF area(QPointF(kMargin, kMargin), size - QSizeF(2 * kMargin, 2 * kMargin));
			painter.setPen(theme.ink);
			painter.setFont(bold);
			const QRectF top(area.left(), area.center().y() - line, area.width(), line);
			painter.drawText(top, Qt::AlignHCenter | Qt::AlignBottom, tr("No AC values"));
			if (!m_hint.isEmpty())
			{
				painter.setPen(theme.label);
				painter.setFont(font);
				painter.drawText(QRectF(area.left(), area.center().y() + 2, area.width(), area.bottom() - area.center().y()),
								 Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap, m_hint);
			}
			painter.restore();
			return;
		}

		// The table: heading, scales, reference, a header row and one row per shown phasor.
		const QString scales = m_scaleI > 0 && m_scaleU > 0
								   ? tr("Full scale: U %1, I %2").arg(measurementText(m_scaleU, QStringLiteral("V")), measurementText(m_scaleI, QStringLiteral("A")))
							   : m_scaleU > 0 ? tr("Full scale: U %1").arg(measurementText(m_scaleU, QStringLiteral("V")))
											  : tr("Full scale: I %1").arg(measurementText(m_scaleI, QStringLiteral("A")));
		const QString reference = m_mode == Mode::Net ? tr("Potential against the reference (0 V)")
								  : m_againstN		  ? tr("Voltages against N")
													  : tr("Voltages against the reference (0 V)");
		const QString headers[] = { tr("Phasor"), tr("Magnitude"), tr("Angle") };
		double widths[3] = { metrics.horizontalAdvance(headers[0]), metrics.horizontalAdvance(headers[1]), metrics.horizontalAdvance(headers[2]) };
		int rows = 0;
		for (const Phasor& phasor : m_phasors)
			if (phasor.shown)
			{
				widths[0] = std::max(widths[0], metrics.horizontalAdvance(phasor.name));
				widths[1] = std::max(widths[1], metrics.horizontalAdvance(magnitudeText(phasor)));
				widths[2] = std::max(widths[2], metrics.horizontalAdvance(angleText(phasor)));
				++rows;
			}
		const double columns = kSampleWidth + kGap + widths[0] + kGap + widths[1] + kGap + widths[2];
		double tableWidth = std::max({ columns, QFontMetricsF(bold).horizontalAdvance(m_title), metrics.horizontalAdvance(scales),
									   metrics.horizontalAdvance(reference) })
							+ 2 * kMargin;
		const bool beside = size.width() >= size.height();
		// A narrow panel (I-045): the table gets at most the panel's width (beside the diagram 60 % of it); the names and
		// the lines above the table are elided to fit. A low one: the rows close up, and the rows that still do not fit
		// are summed up in a last line "+ n more" (beside: the panel's height; below: all but kMinDiagram px).
		const double widest = beside ? size.width() * 0.6 : size.width();
		if (tableWidth > widest)
		{
			widths[0] = std::max(metrics.horizontalAdvance(headers[0]), widths[0] - (tableWidth - widest));
			tableWidth = widest;
		}
		const double room = beside ? size.height() : size.height() - kMinDiagram;
		const auto heightOf = [&line](int count) { return (4 + count) * line + 2 * kMargin; };
		if (heightOf(rows) > room)
			line = metrics.height() + 2;
		int listed = rows;
		if (heightOf(rows) > room)
			listed = std::max(1, int((room - 2 * kMargin) / line) - 5);	// 4 lines above the rows, 1 for "+ n more"
		const double tableHeight = heightOf(listed < rows ? listed + 1 : rows);
		const double textWidth = std::max(0.0, tableWidth - 2 * kMargin);
		const QRectF diagram = beside ? QRectF(0, 0, std::max(0.0, size.width() - tableWidth), size.height())
									  : QRectF(0, 0, size.width(), std::max(0.0, size.height() - tableHeight));
		const QPointF table = beside ? QPointF(diagram.right() + kMargin, kMargin) : QPointF(kMargin, diagram.bottom() + kMargin);

		// The diagram.
		const double radius = std::min(diagram.width(), diagram.height()) / 2 - kMargin - kLabelRoom;
		if (radius > 10)
		{
			const QPointF centre = diagram.center();
			painter.setBrush(Qt::NoBrush);
			painter.setPen(QPen(theme.grid, 1.0));
			painter.drawEllipse(centre, radius, radius);
			painter.setPen(QPen(theme.grid, 1.0, Qt::DotLine));
			painter.drawEllipse(centre, radius / 2, radius / 2);
			painter.setPen(QPen(theme.grid, 1.0));
			painter.drawLine(centre - QPointF(radius + 6, 0), centre + QPointF(radius + 6, 0));
			painter.drawLine(centre - QPointF(0, radius + 6), centre + QPointF(0, radius + 6));
			painter.setPen(theme.label);
			painter.setFont(font);
			const double gap = 8;
			const double box = kLabelRoom * 2;
			painter.drawText(QRectF(centre.x() + radius + gap, centre.y() - line / 2, box, line), Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("0°"));
			painter.drawText(QRectF(centre.x() - radius - gap - box, centre.y() - line / 2, box, line), Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("180°"));
			painter.drawText(QRectF(centre.x() - box / 2, centre.y() - radius - gap - line, box, line), Qt::AlignHCenter | Qt::AlignBottom, QStringLiteral("90°"));
			painter.drawText(QRectF(centre.x() - box / 2, centre.y() + radius + gap, box, line), Qt::AlignHCenter | Qt::AlignTop,
							 QStringLiteral("%1°").arg(QLocale().toString(-90)));
			// Currents first, so the voltages' solid arrows stay on top.
			for (const Phasor::Kind kind : { Phasor::Kind::Current, Phasor::Kind::Voltage })
				for (const Phasor& phasor : m_phasors)
				{
					if (!phasor.shown || phasor.kind != kind)
						continue;
					const double scale = kind == Phasor::Kind::Voltage ? m_scaleU : m_scaleI;
					if (!(scale > 0))
						continue;
					const QPointF tip = centre + QPointF(phasor.value.real() / scale * radius, -phasor.value.imag() / scale * radius);
					painter.setPen(phasorPen(theme, phasor));
					drawArrow(painter, centre, tip, kind == Phasor::Kind::Voltage);
				}
		}

		// The table.
		double y = table.y();
		painter.setFont(bold);
		painter.setPen(theme.ink);
		painter.drawText(QRectF(table.x(), y, tableWidth, line), Qt::AlignLeft | Qt::AlignVCenter,
						 QFontMetricsF(bold).elidedText(m_title, Qt::ElideRight, textWidth));
		y += line;
		painter.setFont(font);
		painter.setPen(theme.label);
		painter.drawText(QRectF(table.x(), y, tableWidth, line), Qt::AlignLeft | Qt::AlignVCenter, metrics.elidedText(scales, Qt::ElideRight, textWidth));
		y += line;
		painter.drawText(QRectF(table.x(), y, tableWidth, line), Qt::AlignLeft | Qt::AlignVCenter, metrics.elidedText(reference, Qt::ElideRight, textWidth));
		y += line;
		const double nameX = table.x() + kSampleWidth + kGap;
		const double magnitudeRight = nameX + widths[0] + kGap + widths[1];
		const double angleRight = magnitudeRight + kGap + widths[2];
		painter.drawText(QRectF(nameX, y, widths[0], line), Qt::AlignLeft | Qt::AlignVCenter, headers[0]);
		painter.drawText(QRectF(magnitudeRight - widths[1], y, widths[1], line), Qt::AlignRight | Qt::AlignVCenter, headers[1]);
		painter.drawText(QRectF(angleRight - widths[2], y, widths[2], line), Qt::AlignRight | Qt::AlignVCenter, headers[2]);
		y += line;
		painter.setPen(QPen(theme.border, 1.0));
		painter.drawLine(QPointF(table.x(), y - 2), QPointF(angleRight, y - 2));
		int drawn = 0;
		for (const Phasor& phasor : m_phasors)
		{
			if (!phasor.shown)
				continue;
			if (drawn == listed)
			{
				painter.setPen(theme.label);
				painter.drawText(QRectF(nameX, y, angleRight - nameX, line), Qt::AlignLeft | Qt::AlignVCenter, tr("+ %1 more").arg(rows - listed));
				break;
			}
			++drawn;
			painter.setPen(phasorPen(theme, phasor));
			const double middle = y + line / 2;
			drawArrow(painter, QPointF(table.x(), middle), QPointF(table.x() + kSampleWidth, middle), phasor.kind == Phasor::Kind::Voltage);
			painter.setPen(theme.ink);
			painter.drawText(QRectF(nameX, y, widths[0], line), Qt::AlignLeft | Qt::AlignVCenter, metrics.elidedText(phasor.name, Qt::ElideMiddle, widths[0]));
			painter.drawText(QRectF(magnitudeRight - widths[1], y, widths[1], line), Qt::AlignRight | Qt::AlignVCenter, magnitudeText(phasor));
			painter.drawText(QRectF(angleRight - widths[2], y, widths[2], line), Qt::AlignRight | Qt::AlignVCenter, angleText(phasor));
			y += line;
		}
		painter.restore();
	}

	QByteArray PhasorRenderer::svg(const QSize& size, const QString& title) const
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
		paint(painter, QSizeF(size));
		painter.end();
		return buffer.data();
	}

	QImage PhasorRenderer::image(const QSize& size) const
	{
		CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		if (size.isEmpty())
			return QImage();
		QImage result(size, QImage::Format_ARGB32_Premultiplied);
		result.fill(Theme::get(m_kind).bg);
		QPainter painter(&result);
		paint(painter, QSizeF(size));
		painter.end();
		return result;
	}

	bool isPhasorFile(const QString& path)
	{
		const QString suffix = QFileInfo(path).suffix().toLower();
		return suffix == QLatin1String("svg") || suffix == QLatin1String("png");
	}

	QByteArray phasorFileBytes(const QString& path, const PhasorRenderer& renderer)
	{
		const QString suffix = QFileInfo(path).suffix().toLower();
		PhasorRenderer print = renderer;
		print.setTheme(Theme::Kind::Print);
		const QSize size(PhasorRenderer::kExportWidth, PhasorRenderer::kExportHeight);
		QByteArray bytes;
		if (suffix == QLatin1String("svg"))
			bytes = print.svg(size, QFileInfo(path).completeBaseName());
		else if (suffix == QLatin1String("png"))
		{
			QBuffer buffer(&bytes);
			buffer.open(QIODevice::WriteOnly);
			print.image(size).save(&buffer, "PNG");
		}
		return bytes;
	}
}
