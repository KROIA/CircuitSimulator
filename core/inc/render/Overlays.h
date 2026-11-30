// @file Overlays.h
// @brief Simulation overlays (05-editor-architecture section 7, layer 7; D6): net colours with the AC phase
// brightness, the current-flow dot offset and the legend. Ported from the web app's netStyle(), drawFlow() and legend.
#pragma once

#include "render/Theme.h"
#include "simulation/NetworkSolver.h"
#include <QRectF>

class QPainter;

namespace CircuitSimulator
{
	namespace Overlay
	{
		// AC is shown in slow motion on simulation time (D-039 Q8): display phase = 2 pi * 0.5 Hz * t_sim. It matches
		// the web app at speed 1, freezes on pause and slows with the speed factor.
		constexpr double kDisplayFrequency = 0.5;	// Hz
		constexpr double kPhaseVolts = 5;			// a node with an AC amplitude above this is a phase
		constexpr double kDcVolts = 1;				// a node above this DC value (and no AC phase) is DC +
		constexpr double kFlowMinCurrent = 1e-3;	// A (|dc| + |ac|); below it no dots (web app I_FLOW)
		constexpr double kFlowSpeed = 2;			// grid units per second, DC (web app 40 px/s)
		constexpr double kFlowSpeedAc = 4;			// grid units per second at the AC peak (web app 80 px/s)
		constexpr double kFlowGap = 0.8;			// grid units between dots (web app 16 px)
		constexpr double kFlowRadius = 2.6 / 20;	// grid units (web app 2.6 px)
	}

	// How a net is stroked while simulating: a colour with an opacity, and for PE the yellow dashes on top.
	struct NetStyle
	{
		QColor colour;
		double alpha = 1.0;
		bool pe = false;
	};

	// The display angle omega * t at simulation time `time` (radians, omega = 2 pi kDisplayFrequency).
	CIRCUIT_SIMULATOR_API double displayAngle(double time);
	// The phase nearest to `angle` (radians, any range): 0 = L1 at 0 deg, 1 = L2 at -120 deg, 2 = L3 at +120 deg.
	CIRCUIT_SIMULATOR_API int nearestPhase(double angle);
	// Brightness (opacity) of a phase at angle `angle`: 0.3 + 0.35 * (1 + sin(omega t + angle)), in [0.3, 1].
	CIRCUIT_SIMULATOR_API double phaseBrightness(double angle, double time);
	// The style of a node with potential label `label` (L1...L3, N, PE, M or empty) and `potential` at simulation
	// time `time` (web app netStyle()): PE, N and M by label; an AC amplitude above kPhaseVolts takes the colour of
	// the nearest phase with phaseBrightness(); a DC value above kDcVolts is DC +; anything else is dead.
	CIRCUIT_SIMULATOR_API NetStyle netStyle(const Theme& theme, const QString& label, const NetworkSolver::Value& potential, double time);

	// Offset of the first flow dot along a piece that carries `current` from its start to its end, in [0, kFlowGap)
	// (web app drawFlow()). DC (|dc| >= |ac|): kFlowSpeed * t in the current's direction. AC: the integral of
	// kFlowSpeedAc * sin(omega t + arg(ac)), so the dots swing back and forth and stand still at the zero crossings.
	// 0 below kFlowMinCurrent.
	CIRCUIT_SIMULATOR_API double flowOffset(const NetworkSolver::Value& current, double time);

	// The legend of the net colours (L1, L2, L3, N, PE, DC +, DC 0 V (M)) in the bottom-right corner of `viewport`
	// (device pixels, the painter unscaled); its rectangle. Drawn by the sheet view while simulating. With `logic`
	// (T-201: the simulated model has logic nets) a second row above them, "Logic:" with 1 (logicHigh), 0 (logicLow),
	// int/real (logicData), X (warn) and Z (dashed, dead); the net colours keep their row at the bottom.
	CIRCUIT_SIMULATOR_API QRectF legendRect(const QRectF& viewport, bool logic = false);
	CIRCUIT_SIMULATOR_API void drawLegend(QPainter& painter, const QRectF& viewport, const Theme& theme, bool logic = false);
}
