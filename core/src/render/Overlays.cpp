// @file Overlays.cpp
// @brief Net style, flow offset and legend of the simulation overlays.
#include "render/Overlays.h"
#include <QCoreApplication>
#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>
#include <cmath>
#include <iterator>
#include <vector>

namespace CircuitSimulator
{
	namespace
	{
		constexpr double kPi = 3.14159265358979323846;

		// The web app's #legend box in pixels.
		constexpr double kLegendMargin = 10;	// from the viewport corner
		constexpr double kLegendPaddingX = 10;
		constexpr double kLegendPaddingY = 6;
		constexpr double kLegendGap = 12;		// between entries
		constexpr double kSwatchWidth = 18;
		constexpr double kSwatchHeight = 4;
		constexpr double kSwatchGap = 5;		// swatch to its text
		constexpr double kLegendRadius = 8;
		constexpr int kLegendFontPixels = 12;

		struct LegendEntry
		{
			const char* text;
			QColor Theme::*colour;	// nullptr: PE
		};

		const LegendEntry kLegend[] = { { QT_TRANSLATE_NOOP("Legend", "L1"), &Theme::l1 },
										{ QT_TRANSLATE_NOOP("Legend", "L2"), &Theme::l2 },
										{ QT_TRANSLATE_NOOP("Legend", "L3"), &Theme::l3 },
										{ QT_TRANSLATE_NOOP("Legend", "N"), &Theme::n },
										{ QT_TRANSLATE_NOOP("Legend", "PE"), nullptr },
										{ QT_TRANSLATE_NOOP("Legend", "DC +"), &Theme::plus },
										{ QT_TRANSLATE_NOOP("Legend", "DC 0 V (M)"), &Theme::m } };

		QFont legendFont()
		{
			QFont font(Theme::fontFamily());
			font.setPixelSize(kLegendFontPixels);
			return font;
		}

		// The text widths of the entries and the box they need.
		QRectF legendLayout(const QRectF& viewport, std::vector<double>* widths)
		{
			const QFontMetricsF metrics(legendFont());
			double width = 2 * kLegendPaddingX - kLegendGap;
			for (const LegendEntry& entry : kLegend)
			{
				const double text = metrics.horizontalAdvance(QCoreApplication::translate("Legend", entry.text));
				if (widths)
					widths->push_back(text);
				width += kSwatchWidth + kSwatchGap + text + kLegendGap;
			}
			// Whole pixels, so the swatches are crisp.
			width = std::ceil(width);
			const double height = std::ceil(2 * kLegendPaddingY + metrics.height());
			return QRectF(std::round(viewport.right() - kLegendMargin - width), std::round(viewport.bottom() - kLegendMargin - height), width, height);
		}
	}

	double displayAngle(double time)
	{
		return 2 * kPi * Overlay::kDisplayFrequency * time;
	}

	int nearestPhase(double angle)
	{
		const double phases[] = { 0, -2 * kPi / 3, 2 * kPi / 3 };
		const auto distance = [angle](double phase)
		{
			const double d = std::fmod(angle - phase, 2 * kPi);
			return std::abs(std::fmod(d + 3 * kPi, 2 * kPi) - kPi);
		};
		int best = 0;
		for (int k = 1; k < 3; ++k)
			if (distance(phases[k]) < distance(phases[best]))
				best = k;
		return best;
	}

	double phaseBrightness(double angle, double time)
	{
		return 0.3 + 0.35 * (1 + std::sin(displayAngle(time) + angle));
	}

	NetStyle netStyle(const Theme& theme, const QString& label, const NetworkSolver::Value& potential, double time)
	{
		if (label == QLatin1String("PE"))
			return { theme.peG, 1.0, true };
		if (label == QLatin1String("N"))
			return { theme.n };
		if (label == QLatin1String("M"))
			return { theme.m };
		if (std::abs(potential.ac) > Overlay::kPhaseVolts)
		{
			const double angle = std::arg(potential.ac);
			const QColor phases[] = { theme.l1, theme.l2, theme.l3 };
			return { phases[nearestPhase(angle)], phaseBrightness(angle, time) };
		}
		if (potential.dc > Overlay::kDcVolts)
			return { theme.plus };
		return { theme.dead };
	}

	double flowOffset(const NetworkSolver::Value& current, double time)
	{
		const double ac = std::abs(current.ac);
		if (std::abs(current.dc) + ac <= Overlay::kFlowMinCurrent)
			return 0.0;
		double offset;
		if (ac > std::abs(current.dc))
		{
			const double omega = 2 * kPi * Overlay::kDisplayFrequency;
			offset = -Overlay::kFlowSpeedAc / omega * std::cos(displayAngle(time) + std::arg(current.ac));
		}
		else
			offset = Overlay::kFlowSpeed * time * (current.dc > 0 ? 1 : -1);
		offset = std::fmod(offset, Overlay::kFlowGap);
		if (offset < 0)
			offset += Overlay::kFlowGap;
		return offset < Overlay::kFlowGap ? offset : 0.0;	// -tiny + gap rounds to gap
	}

	QRectF legendRect(const QRectF& viewport)
	{
		return legendLayout(viewport, nullptr);
	}

	void drawLegend(QPainter& painter, const QRectF& viewport, const Theme& theme)
	{
		std::vector<double> widths;
		const QRectF box = legendLayout(viewport, &widths);
		painter.save();
		painter.setRenderHint(QPainter::Antialiasing);
		painter.setPen(QPen(theme.border, 1));
		painter.setBrush(theme.panel);
		painter.drawRoundedRect(box.adjusted(0.5, 0.5, -0.5, -0.5), kLegendRadius, kLegendRadius);

		painter.setFont(legendFont());
		double x = box.left() + kLegendPaddingX;
		const double middle = box.center().y();
		for (std::size_t i = 0; i < std::size(kLegend); ++i)
		{
			const LegendEntry& entry = kLegend[i];
			const QRectF swatch(std::round(x), std::round(middle - kSwatchHeight / 2), kSwatchWidth, kSwatchHeight);
			QPainterPath rounded;
			rounded.addRoundedRect(swatch, 2, 2);
			painter.setPen(Qt::NoPen);
			if (entry.colour)
				painter.fillPath(rounded, theme.*entry.colour);
			else
			{
				// PE: green and yellow stripes of 5 px (web app repeating-linear-gradient).
				painter.fillPath(rounded, theme.peG);
				painter.save();
				painter.setClipPath(rounded);
				for (double stripe = swatch.left() + 5; stripe < swatch.right(); stripe += 10)
					painter.fillRect(QRectF(stripe, swatch.top(), 5, swatch.height()), theme.peY);
				painter.restore();
			}
			x += kSwatchWidth + kSwatchGap;
			painter.setPen(theme.ink);
			painter.drawText(QRectF(x, box.top(), widths[i] + 1, box.height()), Qt::AlignLeft | Qt::AlignVCenter,
							 QCoreApplication::translate("Legend", entry.text));
			x += widths[i] + kLegendGap;
		}
		painter.restore();
	}
}
