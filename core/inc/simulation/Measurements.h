// @file Measurements.h
// @brief Measurement quantities derived from a frame (T-176, D-060 Q8): P, Q, S and cos phi of a part, the voltage of a
// two-pin part, the largest pin current, and the totals of the sources. Nothing here is stored as a signal.
#pragma once

#include "simulation/Runtime.h"
#include <QLocale>
#include <optional>

namespace CircuitSimulator
{
	// The power a part takes: S = sum over its pins of V * conj(I) (consumer sign), the DC pass added to P. The AC phasors
	// are RMS, so S is in VA. A source delivering power reads negative P (and negative Q when it feeds an inductive load).
	struct PartPower
	{
		double p = 0;		// W, active power (DC plus AC)
		double q = 0;		// var, reactive power (AC only; inductive positive)
		double s = 0;		// VA, apparent power sqrt(p^2 + q^2)
		double pf = 1;		// cos phi = |p| / s, signed by q (negative when q < 0); 1 when s is below kNoPower
		bool ac = false;	// the part carries AC (a pin current with an AC phasor)
	};

	// VA below which a part counts as taking no power (pf 1).
	inline constexpr double kNoPower = 1e-9;

	// The measurement quantities (notation `.p .q .s .pf .u .i`, lower-case).
	namespace MeasureNames
	{
		inline const QString kP = QStringLiteral("p");
		inline const QString kQ = QStringLiteral("q");
		inline const QString kS = QStringLiteral("s");
		inline const QString kPf = QStringLiteral("pf");
		inline const QString kU = QStringLiteral("u");
		inline const QString kI = QStringLiteral("i");
	}

	// The quantity `name` names, matched case-insensitively, in its lower-case spelling; empty when it is none.
	CIRCUIT_SIMULATOR_API QString measurementName(const QString& name);
	// "W", "var", "VA", "" (pf), "V", "A"; empty for an unknown name.
	CIRCUIT_SIMULATOR_API QString measurementUnit(const QString& name);

	// The power of component `component` (index into model.components) in `solution`; nullopt when the component has
	// no pins or the solution does not cover it.
	CIRCUIT_SIMULATOR_API std::optional<PartPower> partPower(const RuntimeModel& model, const ElectricalSolution& solution, int component);
	// The value of quantity `name` (measurementName()) of a component: p, q, s, pf as partPower(); u = V(pin 1) - V(pin 2)
	// of a two-pin part (the signed DC value without an AC part, else the RMS of both, as a potential reads); i = the
	// largest pin current (RMS of DC and AC, unsigned). nullopt when the quantity does not apply (u on a part without
	// exactly two pins) or the component has no pins.
	CIRCUIT_SIMULATOR_API std::optional<double> measurement(const RuntimeModel& model, const ElectricalSolution& solution, int component,
															const QString& name);

	// The same on a frame, by the part's instance path (block instances, then the part's id).
	CIRCUIT_SIMULATOR_API std::optional<PartPower> partPower(const Frame& frame, const InstancePath& part);
	CIRCUIT_SIMULATOR_API std::optional<double> partVoltage(const Frame& frame, const InstancePath& part);
	CIRCUIT_SIMULATOR_API std::optional<double> partCurrent(const Frame& frame, const InstancePath& part);
	// A SignalRef of kind Measure; nullopt for any other kind or a part the frame's model does not have.
	CIRCUIT_SIMULATOR_API std::optional<double> measurement(const Frame& frame, const SignalRef& ref);
	// The sum over the sources (behaviour Source) of the frame: what the supply delivers, in consumer sign (negative P).
	CIRCUIT_SIMULATOR_API PartPower sourceTotal(const Frame& frame);

	// "1.29 kW", "230 W", "15.2 mvar" with an SI prefix (G M k m u) and 4 significant digits in `locale` (decimal comma
	// in German); below 1e-6 it reads 0. `unit` empty: the plain number with 2 decimals (cos phi).
	CIRCUIT_SIMULATOR_API QString measurementText(double value, const QString& unit, const QLocale& locale = QLocale());
}
