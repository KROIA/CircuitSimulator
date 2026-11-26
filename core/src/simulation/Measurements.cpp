// @file Measurements.cpp
// @brief P, Q, S, cos phi, two-pin voltage and pin current from the electrical solution (T-176, D-060 Q8).
#include "simulation/Measurements.h"
#include "model/Keys.h"
#include <algorithm>
#include <cmath>
#include <iterator>

namespace CircuitSimulator
{
	namespace
	{
		using Value = NetworkSolver::Value;

		// RMS of a DC value plus an RMS phasor.
		double effective(const Value& value)
		{
			return std::hypot(value.dc, std::abs(value.ac));
		}

		// As Frame::value reads a potential: the signed DC value without an AC part, else the RMS of both.
		double reading(const Value& value)
		{
			return value.ac == NetworkSolver::Complex() ? value.dc : effective(value);
		}

		// Pins of a component the solution covers; 0 when it covers none.
		std::size_t pinCount(const RuntimeModel& model, const ElectricalSolution& solution, int component)
		{
			if (component < 0 || std::size_t(component) >= model.components.size() || std::size_t(component) >= solution.pinCurrents.size())
				return 0;
			const RuntimeModel::Component& part = model.components[std::size_t(component)];
			return std::min({ part.pins.size(), part.nodes.size(), solution.pinCurrents[std::size_t(component)].size() });
		}

		Value potential(const RuntimeModel& model, const ElectricalSolution& solution, int component, std::size_t pin)
		{
			const int node = model.components[std::size_t(component)].nodes[pin];
			return node >= 0 && std::size_t(node) < solution.nodes.size() ? solution.nodes[std::size_t(node)] : Value();
		}

		int componentOf(const Frame& frame, const InstancePath& part)
		{
			return frame.model && frame.electrical ? frame.model->component(part) : -1;
		}

		PartPower fromComplex(double p, double q, bool ac)
		{
			PartPower power;
			power.p = p;
			power.q = q;
			power.s = std::hypot(p, q);
			power.ac = ac;
			if (power.s >= kNoPower)
				power.pf = std::copysign(std::abs(p) / power.s, q < 0 ? -1.0 : 1.0);
			return power;
		}
	}

	QString measurementName(const QString& name)
	{
		for (const QString* known : { &MeasureNames::kP, &MeasureNames::kQ, &MeasureNames::kS, &MeasureNames::kPf, &MeasureNames::kU, &MeasureNames::kI })
			if (known->compare(name, Qt::CaseInsensitive) == 0)
				return *known;
		return {};
	}

	QString measurementUnit(const QString& name)
	{
		const QString known = measurementName(name);
		if (known == MeasureNames::kP)
			return QStringLiteral("W");
		if (known == MeasureNames::kQ)
			return QStringLiteral("var");
		if (known == MeasureNames::kS)
			return QStringLiteral("VA");
		if (known == MeasureNames::kU)
			return QStringLiteral("V");
		if (known == MeasureNames::kI)
			return QStringLiteral("A");
		return {};
	}

	std::optional<PartPower> partPower(const RuntimeModel& model, const ElectricalSolution& solution, int component)
	{
		const std::size_t pins = pinCount(model, solution, component);
		if (pins == 0)
			return std::nullopt;
		const std::vector<Value>& currents = solution.pinCurrents[std::size_t(component)];
		double dc = 0;
		NetworkSolver::Complex ac;
		bool hasAc = false;
		for (std::size_t k = 0; k < pins; ++k)
		{
			const Value voltage = potential(model, solution, component, k);
			dc += voltage.dc * currents[k].dc;
			ac += voltage.ac * std::conj(currents[k].ac);
			hasAc = hasAc || currents[k].ac != NetworkSolver::Complex();
		}
		return fromComplex(dc + ac.real(), ac.imag(), hasAc);
	}

	std::optional<double> measurement(const RuntimeModel& model, const ElectricalSolution& solution, int component, const QString& name)
	{
		const QString quantity = measurementName(name);
		const std::size_t pins = pinCount(model, solution, component);
		if (pins == 0 || quantity.isEmpty())
			return std::nullopt;
		if (quantity == MeasureNames::kU)
		{
			if (model.components[std::size_t(component)].pins.size() != 2 || pins != 2)
				return std::nullopt;
			Value across = potential(model, solution, component, 0);
			const Value other = potential(model, solution, component, 1);
			across.dc -= other.dc;
			across.ac -= other.ac;
			return reading(across);
		}
		if (quantity == MeasureNames::kI)
		{
			double largest = 0;
			for (const Value& current : solution.pinCurrents[std::size_t(component)])
				largest = std::max(largest, effective(current));
			return largest;
		}
		const PartPower power = *partPower(model, solution, component);
		return quantity == MeasureNames::kP ? power.p : quantity == MeasureNames::kQ ? power.q : quantity == MeasureNames::kS ? power.s : power.pf;
	}

	std::optional<PartPower> partPower(const Frame& frame, const InstancePath& part)
	{
		const int component = componentOf(frame, part);
		return component >= 0 ? partPower(*frame.model, *frame.electrical, component) : std::nullopt;
	}

	std::optional<double> partVoltage(const Frame& frame, const InstancePath& part)
	{
		const int component = componentOf(frame, part);
		return component >= 0 ? measurement(*frame.model, *frame.electrical, component, MeasureNames::kU) : std::nullopt;
	}

	std::optional<double> partCurrent(const Frame& frame, const InstancePath& part)
	{
		const int component = componentOf(frame, part);
		return component >= 0 ? measurement(*frame.model, *frame.electrical, component, MeasureNames::kI) : std::nullopt;
	}

	std::optional<double> measurement(const Frame& frame, const SignalRef& ref)
	{
		if (ref.kind != SignalRef::Kind::Measure)
			return std::nullopt;
		InstancePath path = ref.path;
		path.push_back(ref.instance);
		const int component = componentOf(frame, path);
		return component >= 0 ? measurement(*frame.model, *frame.electrical, component, ref.name) : std::nullopt;
	}

	PartPower sourceTotal(const Frame& frame)
	{
		double p = 0;
		double q = 0;
		bool ac = false;
		if (frame.model && frame.electrical)
			for (std::size_t c = 0; c < frame.model->components.size(); ++c)
				if (frame.model->components[c].behaviour == Keys::kSource)
					if (const std::optional<PartPower> power = partPower(*frame.model, *frame.electrical, int(c)))
					{
						p += power->p;
						q += power->q;
						ac = ac || power->ac;
					}
		return fromComplex(p, q, ac);
	}

	QString measurementText(double value, const QString& unit, const QLocale& locale)
	{
		if (unit.isEmpty())
			return locale.toString(value, 'f', 2);
		const double size = std::abs(value);
		if (size < 1e-6)
			return locale.toString(0) + QLatin1Char(' ') + unit;
		struct Prefix
		{
			double scale;
			const char16_t* text;
		};
		static const Prefix prefixes[] = { { 1e9, u"G" }, { 1e6, u"M" }, { 1e3, u"k" }, { 1, u"" }, { 1e-3, u"m" }, { 1e-6, u"µ" } };
		const Prefix* chosen = &prefixes[std::size(prefixes) - 1];
		for (const Prefix& prefix : prefixes)
			if (size >= prefix.scale * (1 - 5e-5))	// 999.96 W reads 1 kW
			{
				chosen = &prefix;
				break;
			}
		QLocale numbers = locale;
		numbers.setNumberOptions(QLocale::OmitGroupSeparator);
		return numbers.toString(value / chosen->scale, 'g', 4) + QLatin1Char(' ') + QString::fromUtf16(chosen->text) + unit;
	}
}
