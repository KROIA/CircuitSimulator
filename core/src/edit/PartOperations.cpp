// @file PartOperations.cpp
// @brief Part authoring (T-106): behaviour declarations, pin rules, new part, symbol, pins, parameters, actions, metadata.
#include "edit/PartOperations.h"
#include "edit/Operations.h"
#include "model/Formula.h"
#include "model/Keys.h"
#include "model/Wires.h"
#include <QCoreApplication>
#include <algorithm>
#include <set>
#include <utility>

namespace CircuitSimulator
{
	namespace
	{
		const QString kStandardIec = QStringLiteral("IEC");

		LocalizedText texts(const char16_t* english, const char16_t* german)
		{
			return { { QStringLiteral("en"), QString::fromUtf16(english) }, { QStringLiteral("de"), QString::fromUtf16(german) } };
		}

		ParameterDecl parameter(const QString& key, const ParameterValue& value, Exposure exposure, const LocalizedText& label,
								const QString& unit = QString(), std::optional<double> minimum = std::nullopt, std::optional<double> maximum = std::nullopt,
								std::vector<ParameterChoice> choices = {})
		{
			ParameterDecl decl;
			decl.key = key;
			decl.defaultValue = value;
			decl.exposure = exposure;
			decl.label = label;
			decl.unit = unit;
			decl.minimum = minimum;
			decl.maximum = maximum;
			decl.choices = std::move(choices);
			return decl;
		}

		ParameterChoice choice(const QString& value, const LocalizedText& label)
		{
			ParameterChoice made;
			made.value = value;
			made.label = label;
			return made;
		}

		std::vector<ParameterChoice> ratedVoltages()
		{
			std::vector<ParameterChoice> choices;
			for (const double volts : { 12.0, 24.0, 48.0, 110.0, 230.0, 400.0 })
				choices.push_back({ volts, {}, {} });
			return choices;
		}

		ActionDecl action(const QString& key, const ActionBinding& binding, bool required, Exposure exposure, const LocalizedText& label)
		{
			ActionDecl decl;
			decl.key = key;
			decl.defaultBinding = binding;
			decl.required = required;
			decl.exposure = exposure;
			decl.label = label;
			return decl;
		}

		PinDecl pin(const QString& name, int x, int y, bool designated = true)
		{
			PinDecl made;
			made.name = name;
			made.position = QPoint(x, y);
			if (designated)
				made.designation = name;
			return made;
		}

		// A logic pin (T-198): designated by its name, so notation reaches it (K1.OUT).
		PinDecl logicPin(const QString& name, int x, int y, const QString& signalType = Keys::kBit)
		{
			PinDecl made = pin(name, x, y);
			made.domain = Keys::kLogic;
			made.signalType = signalType;
			return made;
		}

		// The data types of a constant (T-198).
		std::vector<ParameterChoice> dataTypes()
		{
			return { choice(Keys::kBit, texts(u"Bit", u"Bit")), choice(Keys::kInt, texts(u"Integer", u"Ganzzahl")),
					 choice(Keys::kReal, texts(u"Real", u"Gleitkommazahl")) };
		}

		// The parameters of the voltage and power rating (Coil, Load).
		std::vector<ParameterDecl> rating(double power)
		{
			return { parameter(Keys::kRatedVoltage, 24.0, Exposure::Editable, texts(u"Rated voltage", u"Bemessungsspannung"), QStringLiteral("V"), 0.1,
							   std::nullopt, ratedVoltages()),
					 parameter(Keys::kPower, power, Exposure::ReadOnly, texts(u"Power", u"Leistung"), QStringLiteral("W"), 0.1) };
		}

		// The over-current protection a source and a transformer read (Breaker).
		std::vector<ParameterDecl> protection()
		{
			return { parameter(Keys::kShortCircuitLimit, 50.0, Exposure::ReadOnly, texts(u"Short-circuit current limit", u"Kurzschlussstromgrenze"),
							   QStringLiteral("A"), 0.0),
					 parameter(Keys::kTripDelay, 0.01, Exposure::ReadOnly, texts(u"Trip delay", u"Ausl\u00f6severz\u00f6gerung"), QStringLiteral("s"), 0.0) };
		}

		// The power factor of a 1~ or 3~ motor (T-175): the angle of its impedance in the AC pass.
		ParameterDecl cosPhi(double value)
		{
			return parameter(Keys::kCosPhi, value, Exposure::Editable, texts(u"Power factor cos \u03c6", u"Leistungsfaktor cos \u03c6"), QString(), 0.0, 1.0);
		}

		ActionDecl resetAction()
		{
			return action(Keys::kReset, {}, false, Exposure::Editable, texts(u"Reset", u"Zur\u00fccksetzen"));
		}

		std::vector<BehaviourInfo> makeBehaviourInfos()
		{
			std::vector<BehaviourInfo> infos;

			BehaviourInfo source{ Keys::kSource, texts(u"Source", u"Quelle"), {}, {}, {}, QStringLiteral("G"), QString(), true };
			source.parameters = { parameter(Keys::kKind, Keys::kDc, Exposure::ReadOnly, texts(u"Kind", u"Art"), QString(), std::nullopt, std::nullopt,
											{ choice(Keys::kDc, texts(u"DC", u"Gleichspannung")), choice(Keys::kAc1, texts(u"AC single-phase", u"Wechselspannung")),
											  choice(Keys::kAc3, texts(u"AC three-phase", u"Drehstrom")),
											  choice(Keys::kPoint, texts(u"Signal source (one potential)", u"Signalquelle (ein Potential)")) }),
								  parameter(Keys::kVoltage, 24.0, Exposure::Editable, texts(u"Voltage", u"Spannung"), QStringLiteral("V"), 0.1),
								  // Read by the point kind only (T-219), so hidden on a new part of the default kind dc.
								  parameter(Keys::kPotential, Keys::kPotentialL1, Exposure::Hidden, texts(u"Potential", u"Potential")),
								  parameter(Keys::kDcVoltage, 24.0, Exposure::Hidden, texts(u"DC voltage (L+)", u"Gleichspannung (L+)"), QStringLiteral("V"), 0.1) };
			for (ParameterDecl& decl : protection())
				source.parameters.push_back(std::move(decl));
			source.actions = { resetAction() };
			source.pins = { pin(QStringLiteral("L+"), 0, -2), pin(QStringLiteral("M"), 0, 2) };
			infos.push_back(source);

			BehaviourInfo earth{ Keys::kEarth, texts(u"Earth", u"Erde"), {}, {}, { pin(QStringLiteral("PE"), 0, -2) }, QString(), QString(), true };
			infos.push_back(earth);

			BehaviourInfo transformer{ Keys::kTransformer, texts(u"Transformer", u"Transformator"), {}, {}, {}, QStringLiteral("T"), QString(), true };
			transformer.parameters = { parameter(Keys::kPrimaryVoltage, 230.0, Exposure::Editable, texts(u"Primary voltage", u"Prim\u00e4rspannung"),
												 QStringLiteral("V"), 0.1),
									   parameter(Keys::kSecondaryVoltage, 24.0, Exposure::Editable, texts(u"Secondary voltage", u"Sekund\u00e4rspannung"),
												 QStringLiteral("V"), 0.1) };
			for (ParameterDecl& decl : protection())
				transformer.parameters.push_back(std::move(decl));
			transformer.actions = { resetAction() };
			transformer.pins = { pin(QStringLiteral("1U1"), -1, -3), pin(QStringLiteral("1U2"), 1, -3), pin(QStringLiteral("2U1"), -1, 3),
								 pin(QStringLiteral("2U2"), 1, 3) };
			infos.push_back(transformer);

			// A new contact starts as an auxiliary contact: it follows its device (02 section 4).
			BehaviourInfo contact{ Keys::kContact, texts(u"Contact", u"Kontakt"), {}, {}, {}, QString(), QString(), true };
			// contactTypes (T-221): NO or NC per pole ("no,nc,..."), empty = every pole as normallyOpen; a switch's contact
			// list sets it.
			contact.parameters = { parameter(Keys::kNormallyOpen, true, Exposure::ReadOnly, texts(u"Normally open", u"Schliesser")),
								   parameter(Keys::kContactTypes, QString(), Exposure::Hidden, texts(u"Contact types", u"Kontaktarten")) };
			ActionSource device;
			device.kind = ActionSource::Kind::Device;
			contact.actions = { action(Keys::kSwitch, { device }, true, Exposure::ReadOnly, texts(u"Switch (from the device)", u"Schalten (vom Betriebsmittel)")),
								action(Keys::kSwitchManual, {}, false, Exposure::Editable, texts(u"Operate by hand", u"Von Hand bet\u00e4tigen")) };
			contact.pins = { pin(QStringLiteral("1"), 0, -2, false), pin(QStringLiteral("2"), 0, 2, false) };
			infos.push_back(contact);

			BehaviourInfo coil{ Keys::kCoil, texts(u"Coil", u"Spule"), rating(4.0), {}, {}, QStringLiteral("K"), Keys::kOutput, true };
			coil.parameters.push_back(parameter(Keys::kTiming, Keys::kNoTiming, Exposure::ReadOnly, texts(u"Timing", u"Zeitverhalten"), QString(), std::nullopt,
												std::nullopt,
												{ choice(Keys::kNoTiming, texts(u"None", u"Keine")), choice(Keys::kOnDelay, texts(u"On-delay", u"Anzugsverz\u00f6gert")),
												  choice(Keys::kOffDelay, texts(u"Off-delay", u"Abfallverz\u00f6gert")) }));
			coil.parameters.push_back(parameter(Keys::kPreset, 0.0, Exposure::Hidden, texts(u"Delay", u"Verz\u00f6gerungszeit"), QStringLiteral("s"), 0.0));
			coil.parameters.push_back(parameter(Keys::kPullInThreshold, 0.7, Exposure::ReadOnly,
												texts(u"Pull-in threshold (share of rated voltage)", u"Anzugsschwelle (Anteil der Bemessungsspannung)"), QString(), 0.0, 1.0));
			coil.parameters.push_back(parameter(Keys::kDropOutThreshold, 0.5, Exposure::ReadOnly,
												texts(u"Drop-out threshold (share of rated voltage)", u"Abfallschwelle (Anteil der Bemessungsspannung)"), QString(), 0.0, 1.0));
			coil.parameters.push_back(parameter(Keys::kPullInDelay, 0.015, Exposure::ReadOnly, texts(u"Pull-in time", u"Anzugszeit"), QStringLiteral("s"), 0.0));
			coil.parameters.push_back(parameter(Keys::kDropOutDelay, 0.01, Exposure::ReadOnly, texts(u"Drop-out time", u"Abfallzeit"), QStringLiteral("s"), 0.0));
			coil.pins = { pin(QStringLiteral("A1"), 0, -2), pin(QStringLiteral("A2"), 0, 2) };
			infos.push_back(coil);

			BehaviourInfo load{ Keys::kLoad, texts(u"Load", u"Verbraucher"), rating(3.0), {}, {}, QStringLiteral("P"), QString(), true };
			load.parameters.push_back(cosPhi(1.0));
			load.pins = { pin(QStringLiteral("X1"), 0, -2), pin(QStringLiteral("X2"), 0, 2) };
			infos.push_back(load);

			// Selector switch 0-I-II (T-164): two NO poles 1-2 and 3-4 (T-216), pole k closed in position k; switchManual steps on.
			BehaviourInfo selector{ Keys::kSelector, texts(u"Selector switch", u"Wahlschalter"), {}, {}, {}, QStringLiteral("S"), QString(), true };
			ActionSource click;
			click.kind = ActionSource::Kind::Mouse;
			click.mode = ActionSource::Mode::Hold;
			selector.actions = { action(Keys::kSwitchManual, { click }, false, Exposure::Editable, texts(u"Next position", u"N\u00e4chste Stellung")),
								 action(Keys::kSelect0, {}, false, Exposure::Editable, texts(u"Position 0", u"Stellung 0")),
								 action(Keys::kSelect1, {}, false, Exposure::Editable, texts(u"Position I", u"Stellung I")),
								 action(Keys::kSelect2, {}, false, Exposure::Editable, texts(u"Position II", u"Stellung II")) };
			selector.pins = { pin(QStringLiteral("1"), 0, -2), pin(QStringLiteral("2"), 0, 2), pin(QStringLiteral("3"), 2, -2), pin(QStringLiteral("4"), 2, 2) };
			infos.push_back(selector);

			// Terminal, socket outlet (T-164): connection points only. A one-pin part is a terminal of a strip (its device).
			BehaviourInfo terminal{ Keys::kTerminal, texts(u"Terminal", u"Klemme"), {}, {}, { pin(QStringLiteral("1"), 0, 0, false) }, QStringLiteral("X"),
									QString(), true };
			infos.push_back(terminal);

			BehaviourInfo motor{ Keys::kMotor3, texts(u"Three-phase motor", u"Drehstrommotor"), {}, {}, {}, QStringLiteral("M"), QString(), true };
			motor.parameters = { parameter(Keys::kWindingResistance, 320.0, Exposure::ReadOnly, texts(u"Winding resistance", u"Wicklungswiderstand"),
										   QString::fromUtf16(u"\u03a9"), 0.0),
								 parameter(Keys::kRatedVoltage, 400.0, Exposure::Editable, texts(u"Rated voltage (delta)", u"Bemessungsspannung (Dreieck)"),
										   QStringLiteral("V"), 0.1),
								 parameter(Keys::kRatedCurrent, 2.2, Exposure::Editable, texts(u"Rated current", u"Bemessungsstrom"), QStringLiteral("A"), 0.01),
								 parameter(Keys::kLoadFactor, 1.0, Exposure::Editable, texts(u"Load (share of rated load)", u"Last (Anteil der Bemessungslast)"),
										   QString(), 0.0, 1.5),
								 cosPhi(0.85) };
			motor.pins = { pin(QStringLiteral("U"), -2, -2), pin(QStringLiteral("V"), 0, -2), pin(QStringLiteral("W"), 2, -2), pin(QStringLiteral("PE"), 0, 2) };
			infos.push_back(motor);

			// MCB or motor protection switch (T-165), fuse, RCD, overload relay (T-171): poles pairwise; switchManual (a click)
			// switches it on or off.
			BehaviourInfo protection{ Keys::kProtection, texts(u"Protective device", u"Schutzger\u00e4t"), {}, {}, {}, QStringLiteral("F"), Keys::kClosed, true };
			protection.parameters = {
				parameter(Keys::kKind, Keys::kMcb, Exposure::ReadOnly, texts(u"Kind", u"Art"), QString(), std::nullopt, std::nullopt,
						  { choice(Keys::kMcb, texts(u"Miniature circuit breaker", u"Leitungsschutzschalter")),
							choice(Keys::kMps, texts(u"Motor protection switch", u"Motorschutzschalter")),
							choice(Keys::kFuse, texts(u"Fuse", u"Schmelzsicherung")),
							choice(Keys::kRcd, texts(u"Residual current device", u"Fehlerstromschutzschalter")),
							choice(Keys::kOverload, texts(u"Thermal overload relay", u"Motorschutzrelais")) }),
				parameter(Keys::kRatedCurrent, 10.0, Exposure::Editable, texts(u"Rated current", u"Bemessungsstrom"), QStringLiteral("A"), 0.1),
				parameter(Keys::kCurve, Keys::kCurveB, Exposure::Editable, texts(u"Tripping characteristic", u"Ausl\u00f6secharakteristik"), QString(),
						  std::nullopt, std::nullopt, { choice(Keys::kCurveB, texts(u"B", u"B")), choice(Keys::kCurveC, texts(u"C", u"C")) }),
				parameter(Keys::kTimeConstant, 156.0, Exposure::ReadOnly, texts(u"Thermal time constant", u"Thermische Zeitkonstante"), QStringLiteral("s"), 0.0),
				parameter(Keys::kCurrentSetting, 1.0, Exposure::Hidden, texts(u"Current setting", u"Stromeinstellung"), QStringLiteral("A"), 0.0),
				parameter(Keys::kTripClass, 10.0, Exposure::Hidden, texts(u"Trip class", u"Ausl\u00f6seklasse"), QString(), 0.0),
				parameter(Keys::kMagneticTrip, 13.0, Exposure::Hidden,
						  texts(u"Magnetic trip (multiple of the setting)", u"Magnetausl\u00f6sung (Vielfaches der Einstellung)"), QString(), 0.0),
				parameter(Keys::kTripRatio, 1.13, Exposure::ReadOnly,
						  texts(u"Thermal trip (multiple of the setting)", u"Thermische Ausl\u00f6sung (Vielfaches der Einstellung)"), QString(), 1.0),
				parameter(Keys::kResidualCurrent, 0.03, Exposure::Hidden, texts(u"Rated residual current", u"Bemessungsfehlerstrom"), QStringLiteral("A"), 0.0),
				parameter(Keys::kTripDelay, 0.02, Exposure::Hidden, texts(u"Residual current trip delay", u"Ausl\u00f6severz\u00f6gerung Fehlerstrom"),
						  QStringLiteral("s"), 0.0) };
			protection.actions = { action(Keys::kSwitchManual, { click }, false, Exposure::Editable,
										  texts(u"Switch on and off by hand", u"Von Hand ein- und ausschalten")),
								   action(Keys::kReplace, {}, false, Exposure::Editable, texts(u"Replace the fuse links", u"Sicherungseins\u00e4tze ersetzen")),
								   action(Keys::kTest, {}, false, Exposure::Editable, texts(u"Test button", u"Pr\u00fcftaste")),
								   action(Keys::kReset, {}, false, Exposure::Editable, texts(u"Reset", u"R\u00fccksetzen")) };
			protection.pins = { pin(QStringLiteral("1"), 0, -2), pin(QStringLiteral("2"), 0, 2) };
			infos.push_back(protection);

			// Resistor, inductor, capacitor, potentiometer (T-175): two pins (three for a potentiometer, wiper 2); the analog
			// `position` moves a potentiometer's wiper (mouse wheel).
			BehaviourInfo passive{ Keys::kPassive, texts(u"Passive component", u"Passives Bauelement"), {}, {}, {}, QStringLiteral("R"), QString(), true };
			passive.parameters = {
				parameter(Keys::kKind, Keys::kResistor, Exposure::ReadOnly, texts(u"Kind", u"Art"), QString(), std::nullopt, std::nullopt,
						  { choice(Keys::kResistor, texts(u"Resistor", u"Widerstand")), choice(Keys::kInductor, texts(u"Inductor", u"Spule")),
							choice(Keys::kCapacitor, texts(u"Capacitor", u"Kondensator")),
							choice(Keys::kPotentiometer, texts(u"Potentiometer", u"Potentiometer")) }),
				parameter(Keys::kResistance, 100.0, Exposure::Editable, texts(u"Resistance", u"Widerstand"), QString::fromUtf16(u"\u03a9"), 0.0),
				parameter(Keys::kInductance, 0.1, Exposure::Hidden, texts(u"Inductance", u"Induktivit\u00e4t"), QStringLiteral("H"), 0.0),
				parameter(Keys::kCapacitance, 1e-5, Exposure::Hidden, texts(u"Capacitance", u"Kapazit\u00e4t"), QStringLiteral("F"), 0.0) };
			ActionSource wheel;
			wheel.kind = ActionSource::Kind::Mouse;
			ActionDecl position = action(Keys::kPosition, { wheel }, false, Exposure::Editable, texts(u"Wiper position", u"Schleiferstellung"));
			position.type = ActionType::Analog;
			position.minimum = 0.0;
			position.maximum = 100.0;
			position.step = 1.0;
			position.unit = QStringLiteral("%");
			passive.actions = { position };
			passive.pins = { pin(QStringLiteral("1"), 0, -2), pin(QStringLiteral("2"), 0, 2) };
			infos.push_back(passive);

			// Voltmeter, ammeter, wattmeter, multimeter (T-178): + and - (a wattmeter I+ I- U+ U-, a multimeter COM V/ohm A);
			// a multimeter's mode (a number) can be switched while running.
			BehaviourInfo instrument{ Keys::kInstrument, texts(u"Measuring instrument", u"Messger\u00e4t"), {}, {}, {}, QStringLiteral("P"), QString(), true };
			const auto modeChoice = [](double value, const LocalizedText& label) {
				ParameterChoice made;
				made.value = value;
				made.label = label;
				return made;
			};
			ParameterDecl mode = parameter(Keys::kMode, 0.0, Exposure::Editable, texts(u"Measuring mode", u"Messart"), QString(), 0.0, 4.0,
										   { modeChoice(0, texts(u"V DC", u"V Gleichspannung")), modeChoice(1, texts(u"V AC", u"V Wechselspannung")),
											 modeChoice(2, texts(u"A", u"A")), modeChoice(3, texts(u"Resistance \u03a9", u"Widerstand \u03a9")),
											 modeChoice(4, texts(u"Continuity", u"Durchgang")) });
			mode.tunable = true;
			instrument.parameters = {
				parameter(Keys::kKind, Keys::kVoltmeter, Exposure::ReadOnly, texts(u"Kind", u"Art"), QString(), std::nullopt, std::nullopt,
						  { choice(Keys::kVoltmeter, texts(u"Voltmeter", u"Spannungsmesser")), choice(Keys::kAmmeter, texts(u"Ammeter", u"Strommesser")),
							choice(Keys::kWattmeter, texts(u"Wattmeter", u"Leistungsmesser")), choice(Keys::kMultimeter, texts(u"Multimeter", u"Multimeter")) }),
				mode };
			instrument.pins = { pin(QStringLiteral("+"), 0, -2), pin(QStringLiteral("-"), 0, 2) };
			infos.push_back(instrument);

			// Power supply (T-179): input L N PE, output L+ M; the output voltage, its current limit and the efficiency can
			// be changed while running; it drives its device with `on` (DC OK).
			BehaviourInfo supply{ Keys::kPowerSupply, texts(u"Power supply", u"Netzgerät"), {}, {}, {}, QStringLiteral("T"), Keys::kOn, true };
			ParameterDecl outputVoltage = parameter(Keys::kRatedVoltage, 24.0, Exposure::Editable, texts(u"Output voltage", u"Ausgangsspannung"),
													QStringLiteral("V"), 0.1);
			ParameterDecl outputCurrent = parameter(Keys::kRatedCurrent, 5.0, Exposure::Editable, texts(u"Rated output current", u"Ausgangsnennstrom"),
													QStringLiteral("A"), 0.01);
			ParameterDecl efficiency = parameter(Keys::kEfficiency, 0.9, Exposure::Editable, texts(u"Efficiency", u"Wirkungsgrad"), QString(), 0.01, 1.0);
			outputVoltage.tunable = true;
			outputCurrent.tunable = true;
			efficiency.tunable = true;
			supply.parameters = {
				parameter(Keys::kInputVoltage, 230.0, Exposure::ReadOnly, texts(u"Rated input voltage", u"Eingangsnennspannung"), QStringLiteral("V"), 0.1),
				outputVoltage,
				outputCurrent,
				efficiency,
				parameter(Keys::kPullInThreshold, 0.85, Exposure::ReadOnly,
						  texts(u"Switch-on threshold (share of rated input voltage)", u"Einschaltschwelle (Anteil der Eingangsnennspannung)"), QString(), 0.0, 1.0),
				parameter(Keys::kDropOutThreshold, 0.75, Exposure::ReadOnly,
						  texts(u"Switch-off threshold (share of rated input voltage)", u"Ausschaltschwelle (Anteil der Eingangsnennspannung)"), QString(), 0.0, 1.0) };
			supply.pins = { pin(QStringLiteral("L"), -2, -4), pin(QStringLiteral("N"), 0, -4), pin(QStringLiteral("PE"), 2, -4),
							pin(QStringLiteral("L+"), -2, 4), pin(QStringLiteral("M"), 2, 4) };
			infos.push_back(supply);

			// Logic parts (T-197, T-198, D-065 Q4/Q5): signal flow left to right, inputs at x = -3, outputs at x = 3.
			BehaviourInfo gate{ Keys::kGate, texts(u"Logic gate", u"Logikgatter"), {}, {}, {}, QStringLiteral("K"), QString(), true };
			gate.parameters = { parameter(Keys::kKind, Keys::kAnd, Exposure::ReadOnly, texts(u"Kind", u"Art"), QString(), std::nullopt, std::nullopt,
										  { choice(Keys::kAnd, texts(u"AND", u"UND")), choice(Keys::kOr, texts(u"OR", u"ODER")),
											choice(Keys::kXor, texts(u"XOR", u"Exklusiv-ODER")), choice(Keys::kNot, texts(u"NOT", u"NICHT")),
											choice(Keys::kNand, texts(u"NAND", u"NAND")), choice(Keys::kNor, texts(u"NOR", u"NOR")) }) };
			gate.pins = { logicPin(QStringLiteral("IN1"), -3, -1), logicPin(QStringLiteral("IN2"), -3, 1), logicPin(QStringLiteral("OUT"), 3, 0) };
			infos.push_back(gate);

			BehaviourInfo clock{ Keys::kClock, texts(u"Clock generator", u"Taktgeber"), {}, {}, {}, QStringLiteral("G"), QString(), true };
			ParameterDecl period = parameter(Keys::kPeriod, 1.0, Exposure::Editable, texts(u"Period", u"Periodendauer"), QStringLiteral("s"), 0.0);
			ParameterDecl duty = parameter(Keys::kDuty, 0.5, Exposure::Editable, texts(u"Duty cycle", u"Tastgrad"), QString(), 0.0, 1.0);
			period.tunable = true;
			duty.tunable = true;
			clock.parameters = { period, duty };
			clock.pins = { logicPin(QStringLiteral("OUT"), 3, 0) };
			infos.push_back(clock);

			BehaviourInfo constant{ Keys::kConstant, texts(u"Constant", u"Konstante"), {}, {}, {}, QString(), QString(), true };
			ParameterDecl value = parameter(Keys::kValue, 1.0, Exposure::Editable, texts(u"Value", u"Wert"));
			value.tunable = true;
			constant.parameters = { parameter(Keys::kDataType, Keys::kBit, Exposure::ReadOnly, texts(u"Data type", u"Datentyp"), QString(), std::nullopt,
											  std::nullopt, dataTypes()),
									value };
			constant.pins = { logicPin(QStringLiteral("OUT"), 3, 0) };
			infos.push_back(constant);

			BehaviourInfo logicSwitch{ Keys::kLogicSwitch, texts(u"Logic switch", u"Logikschalter"), {}, {}, {}, QStringLiteral("S"), QString(), true };
			logicSwitch.parameters = { parameter(Keys::kInitialState, false, Exposure::Editable, texts(u"Initial state on", u"Anfangszustand ein")) };
			ActionSource toggle;
			toggle.kind = ActionSource::Kind::Mouse;
			toggle.mode = ActionSource::Mode::Toggle;
			logicSwitch.actions = { action(Keys::kSwitchManual, { toggle }, false, Exposure::Editable, texts(u"Operate by hand", u"Von Hand betätigen")) };
			logicSwitch.pins = { logicPin(QStringLiteral("OUT"), 3, 0) };
			infos.push_back(logicSwitch);

			BehaviourInfo indicator{ Keys::kIndicator, texts(u"Indicator", u"Logikanzeige"), {}, {}, {}, QStringLiteral("P"), QString(), true };
			indicator.pins = { logicPin(QStringLiteral("IN"), -2, 0) };
			infos.push_back(indicator);

			BehaviourInfo display{ Keys::kDisplay, texts(u"Numeric display", u"Zahlenanzeige"), {}, {}, {}, QStringLiteral("P"), QString(), true };
			display.parameters = { parameter(Keys::kDecimals, 0.0, Exposure::Editable, texts(u"Decimals", u"Nachkommastellen"), QString(), 0.0, 6.0),
								   parameter(Keys::kUnit, QString(), Exposure::Editable, texts(u"Unit", u"Einheit")) };
			display.pins = { logicPin(QStringLiteral("IN"), -3, 0, Keys::kInt) };
			infos.push_back(display);

			// Electrical <-> logic bridge (T-200, D-065 Q8): electrical pins first, the logic pin last; a new part is a digital
			// input (I, M -> OUT).
			BehaviourInfo bridge{ Keys::kBridge, texts(u"Electrical/logic bridge", u"Brücke Elektrik/Logik"), {}, {}, {}, QStringLiteral("K"), QString(), true };
			bridge.parameters = {
				parameter(Keys::kKind, Keys::kDi, Exposure::ReadOnly, texts(u"Kind", u"Art"), QString(), std::nullopt, std::nullopt,
						  { choice(Keys::kDi, texts(u"Digital input", u"Digitaleingang")), choice(Keys::kDo, texts(u"Digital output", u"Digitalausgang")),
							choice(Keys::kRelay, texts(u"Relay output", u"Relaisausgang")), choice(Keys::kAi, texts(u"Analog input", u"Analogeingang")),
							choice(Keys::kAo, texts(u"Analog output", u"Analogausgang")) }),
				parameter(Keys::kHighThreshold, 15.0, Exposure::ReadOnly, texts(u"Switch-on threshold", u"Einschaltschwelle"), QStringLiteral("V")),
				parameter(Keys::kLowThreshold, 5.0, Exposure::ReadOnly, texts(u"Switch-off threshold", u"Ausschaltschwelle"), QStringLiteral("V")),
				parameter(Keys::kResistance, 3300.0, Exposure::ReadOnly, texts(u"Input resistance", u"Eingangswiderstand"), QString::fromUtf16(u"Ω"), 0.0),
				parameter(Keys::kRatedCurrent, 0.5, Exposure::Hidden, texts(u"Rated current", u"Bemessungsstrom"), QStringLiteral("A"), 0.0),
				parameter(Keys::kPullInDelay, 0.01, Exposure::Hidden, texts(u"Pull-in delay", u"Anzugsverzögerung"), QStringLiteral("s"), 0.0),
				parameter(Keys::kDropOutDelay, 0.005, Exposure::Hidden, texts(u"Drop-out delay", u"Abfallverzögerung"), QStringLiteral("s"), 0.0),
				parameter(Keys::kScaleMin, 0.0, Exposure::Hidden, texts(u"Value at 0 V", u"Wert bei 0 V")),
				parameter(Keys::kScaleMax, 10.0, Exposure::Hidden, texts(u"Value at 10 V", u"Wert bei 10 V")) };
			bridge.pins = { pin(QStringLiteral("I"), 0, -3), pin(QStringLiteral("M"), 0, 3), logicPin(QStringLiteral("OUT"), 3, 0) };
			infos.push_back(bridge);

			// IEC 61131-3 function blocks (T-199, D-065 Q4/Q5): FBD boxes, inputs left on the rows y -1 and 1, outputs right; a
			// side with one pin opposite two has it on the first row, one pin on each side sits at y 0. A new part is the
			// first kind of each.
			const auto tunablePreset = [](double value, const LocalizedText& label, const QString& unit) {
				ParameterDecl preset = parameter(Keys::kPreset, value, Exposure::Editable, label, unit, 0.0);
				preset.tunable = true;
				return preset;
			};
			const auto kindOf = [](const QString& value, std::vector<ParameterChoice> choices) {
				return parameter(Keys::kKind, value, Exposure::ReadOnly, texts(u"Kind", u"Art"), QString(), std::nullopt, std::nullopt, std::move(choices));
			};
			const auto numberTypes = []() {
				return parameter(Keys::kDataType, Keys::kInt, Exposure::ReadOnly, texts(u"Data type", u"Datentyp"), QString(), std::nullopt, std::nullopt,
								 { choice(Keys::kInt, texts(u"Integer", u"Ganzzahl")), choice(Keys::kReal, texts(u"Real", u"Gleitkommazahl")) });
			};

			BehaviourInfo timer{ Keys::kTimer, texts(u"Timer (IEC)", u"Zeitglied (IEC)"), {}, {}, {}, QStringLiteral("K"), QString(), true };
			timer.parameters = { kindOf(Keys::kTon, { choice(Keys::kTon, texts(u"On-delay TON", u"Einschaltverzögerung TON")),
													  choice(Keys::kTof, texts(u"Off-delay TOF", u"Ausschaltverzögerung TOF")),
													  choice(Keys::kTp, texts(u"Pulse TP", u"Impuls TP")) }),
								 tunablePreset(5.0, texts(u"Preset time PT", u"Vorgabezeit PT"), QStringLiteral("s")) };
			timer.pins = { logicPin(QStringLiteral("IN"), -3, -1), logicPin(QStringLiteral("Q"), 3, -1), logicPin(QStringLiteral("ET"), 3, 1, Keys::kReal) };
			infos.push_back(timer);

			BehaviourInfo counter{ Keys::kCounter, texts(u"Counter (IEC)", u"Zähler (IEC)"), {}, {}, {}, QStringLiteral("K"), QString(), true };
			counter.parameters = { kindOf(Keys::kCtu, { choice(Keys::kCtu, texts(u"Up counter CTU", u"Vorwärtszähler CTU")),
														choice(Keys::kCtd, texts(u"Down counter CTD", u"Rückwärtszähler CTD")) }),
								   tunablePreset(5.0, texts(u"Preset value PV", u"Vorgabewert PV"), QString()) };
			counter.pins = { logicPin(QStringLiteral("CU"), -3, -1), logicPin(QStringLiteral("R"), -3, 1), logicPin(QStringLiteral("Q"), 3, -1),
							 logicPin(QStringLiteral("CV"), 3, 1, Keys::kInt) };
			infos.push_back(counter);

			BehaviourInfo flipFlop{ Keys::kFlipFlop, texts(u"Flip-flop (IEC)", u"Flipflop (IEC)"), {}, {}, {}, QStringLiteral("K"), QString(), true };
			flipFlop.parameters = { kindOf(Keys::kSr, { choice(Keys::kSr, texts(u"Set-dominant SR", u"Setzdominant SR")),
														choice(Keys::kRs, texts(u"Reset-dominant RS", u"Rücksetzdominant RS")) }),
									parameter(Keys::kInitialState, false, Exposure::Editable, texts(u"Initial state Q1", u"Anfangszustand Q1")) };
			flipFlop.pins = { logicPin(QStringLiteral("S1"), -3, -1), logicPin(QStringLiteral("R"), -3, 1), logicPin(QStringLiteral("Q1"), 3, -1) };
			infos.push_back(flipFlop);

			BehaviourInfo edge{ Keys::kEdge, texts(u"Edge detection (IEC)", u"Flankenerkennung (IEC)"), {}, {}, {}, QStringLiteral("K"), QString(), true };
			edge.parameters = { kindOf(Keys::kRising, { choice(Keys::kRising, texts(u"Rising edge R_TRIG", u"Steigende Flanke R_TRIG")),
														choice(Keys::kFalling, texts(u"Falling edge F_TRIG", u"Fallende Flanke F_TRIG")) }) };
			edge.pins = { logicPin(QStringLiteral("CLK"), -3, 0), logicPin(QStringLiteral("Q"), 3, 0) };
			infos.push_back(edge);

			BehaviourInfo compare{ Keys::kCompare, texts(u"Comparison (IEC)", u"Vergleich (IEC)"), {}, {}, {}, QStringLiteral("K"), QString(), true };
			compare.parameters = { kindOf(Keys::kGt, { choice(Keys::kGt, texts(u"Greater GT", u"Grösser GT")), choice(Keys::kGe, texts(u"Greater or equal GE", u"Grösser oder gleich GE")),
													   choice(Keys::kEq, texts(u"Equal EQ", u"Gleich EQ")), choice(Keys::kNe, texts(u"Not equal NE", u"Ungleich NE")),
													   choice(Keys::kLe, texts(u"Less or equal LE", u"Kleiner oder gleich LE")), choice(Keys::kLt, texts(u"Less LT", u"Kleiner LT")) }),
								   numberTypes(), parameter(Keys::kTolerance, 1e-6, Exposure::Editable, texts(u"Tolerance (real EQ, NE)", u"Toleranz (Gleitkomma EQ, NE)"), QString(), 0.0) };
			compare.pins = { logicPin(QStringLiteral("IN1"), -3, -1, Keys::kInt), logicPin(QStringLiteral("IN2"), -3, 1, Keys::kInt), logicPin(QStringLiteral("OUT"), 3, -1) };
			infos.push_back(compare);

			BehaviourInfo arithmetic{ Keys::kArithmetic, texts(u"Arithmetic (IEC)", u"Arithmetik (IEC)"), {}, {}, {}, QStringLiteral("K"), QString(), true };
			arithmetic.parameters = { kindOf(Keys::kAdd, { choice(Keys::kAdd, texts(u"Add ADD", u"Addieren ADD")), choice(Keys::kSub, texts(u"Subtract SUB", u"Subtrahieren SUB")),
														   choice(Keys::kMul, texts(u"Multiply MUL", u"Multiplizieren MUL")), choice(Keys::kDiv, texts(u"Divide DIV", u"Dividieren DIV")) }),
									  numberTypes() };
			arithmetic.pins = { logicPin(QStringLiteral("IN1"), -3, -1, Keys::kInt), logicPin(QStringLiteral("IN2"), -3, 1, Keys::kInt),
								logicPin(QStringLiteral("OUT"), 3, -1, Keys::kInt) };
			infos.push_back(arithmetic);

			BehaviourInfo convert{ Keys::kConvert, texts(u"Type conversion (IEC)", u"Typwandlung (IEC)"), {}, {}, {}, QStringLiteral("K"), QString(), true };
			convert.parameters = { kindOf(Keys::kBoolToInt, { choice(Keys::kBoolToInt, texts(u"BOOL_TO_INT", u"BOOL_TO_INT")), choice(Keys::kIntToReal, texts(u"INT_TO_REAL", u"INT_TO_REAL")),
															  choice(Keys::kRealToInt, texts(u"REAL_TO_INT", u"REAL_TO_INT")) }) };
			convert.pins = { logicPin(QStringLiteral("IN"), -3, 0), logicPin(QStringLiteral("OUT"), 3, 0, Keys::kInt) };
			infos.push_back(convert);

			// A port's pin is the block's pin (01 rule 5): it is not authored.
			BehaviourInfo port{ Keys::kPort, texts(u"Port", u"Port"), {}, {}, { pin(QStringLiteral("1"), -2, 0, false) }, QString(), QString(), false };
			port.parameters = {
				parameter(Keys::kName, QString(), Exposure::Editable, texts(u"Name", u"Name")),
				parameter(Keys::kDirection, Keys::kBidir, Exposure::ReadOnly, texts(u"Direction", u"Richtung"), QString(), std::nullopt, std::nullopt,
						  { choice(Keys::kIn, texts(u"Input", u"Eingang")), choice(Keys::kOut, texts(u"Output", u"Ausgang")),
							choice(Keys::kBidir, texts(u"Bidirectional", u"Bidirektional")) }),
				parameter(Keys::kDomain, Keys::kElectrical, Exposure::Editable, texts(u"Domain", u"Dom\u00e4ne"), QString(), std::nullopt, std::nullopt,
						  { choice(Keys::kElectrical, texts(u"Electrical", u"Elektrisch")), choice(QStringLiteral("logic"), texts(u"Logic", u"Logik")),
							choice(QStringLiteral("pneumatic"), texts(u"Pneumatic", u"Pneumatik")), choice(QStringLiteral("hydraulic"), texts(u"Hydraulic", u"Hydraulik")),
							choice(QStringLiteral("mechanical"), texts(u"Mechanical", u"Mechanik")),
							choice(QStringLiteral("electronics"), texts(u"Electronics", u"Elektronik")) }),
				parameter(Keys::kBusType, QString(), Exposure::Editable, texts(u"Bus type", u"Bustyp")),
				// T-196: the signal type of a logic port (ignored on the other domains).
				parameter(Keys::kSignalType, Keys::kBit, Exposure::Editable, texts(u"Signal type", u"Signaltyp"), QString(), std::nullopt, std::nullopt,
						  { choice(Keys::kBit, texts(u"Bit", u"Bit")), choice(Keys::kInt, texts(u"Integer", u"Ganzzahl")),
							choice(Keys::kReal, texts(u"Real", u"Gleitkommazahl")) }),
			};
			infos.push_back(port);
			return infos;
		}

		QString idText(const QUuid& id)
		{
			return id.toString(QUuid::WithoutBraces);
		}

		QString valueText(const ParameterValue& value)
		{
			if (const bool* on = std::get_if<bool>(&value))
				return *on ? QStringLiteral("true") : QStringLiteral("false");
			if (const double* number = std::get_if<double>(&value))
				return QString::number(*number);
			if (const Formula* formula = std::get_if<Formula>(&value))
				return QLatin1Char('=') + formula->text;
			return std::get<QString>(value);
		}

		// The definition to check before a change; nullptr (refused) when it is missing, of an unknown kind or read-only.
		const Definition* changeable(Transaction& transaction, const QUuid& id)
		{
			const Definition* current = transaction.project().definition(id);
			if (!current || current->kind() == Definition::Kind::Unknown)
			{
				transaction.refuse(QStringLiteral("edit.unknownDefinition"), { idText(id) });
				return nullptr;
			}
			if (current->readOnly())
			{
				transaction.refuse(QStringLiteral("edit.readOnlyDefinition"), { idText(id), localized(current->name, QStringLiteral("en")), current->origin.name });
				return nullptr;
			}
			return current;
		}

		const Definition* changeablePart(Transaction& transaction, const QUuid& id)
		{
			const Definition* current = changeable(transaction, id);
			if (current && current->kind() != Definition::Kind::Part)
			{
				transaction.refuse(QStringLiteral("edit.notPart"), { idText(id) });
				return nullptr;
			}
			return current;
		}

		// A plain symbol around `pins`: a rectangle body between the pin rows, a lead from each pin to the body and the
		// text field {tag} right of it.
		Symbol defaultSymbol(const std::vector<PinDecl>& pins)
		{
			int minX = 0, maxX = 0, minY = -2, maxY = 2;
			if (!pins.empty())
			{
				minX = maxX = pins.front().position.x();
				minY = maxY = pins.front().position.y();
				for (const PinDecl& p : pins)
				{
					minX = std::min(minX, p.position.x());
					maxX = std::max(maxX, p.position.x());
					minY = std::min(minY, p.position.y());
					maxY = std::max(maxY, p.position.y());
				}
			}
			const double left = minX - 1;
			const double right = maxX + 1;
			const double top = minY + 1;
			const double bottom = std::max(double(maxY - 1), top + 2);

			Symbol symbol;
			SymbolShape body;
			body.type = SymbolShape::Type::Rect;
			body.points = { QPointF(left, top), QPointF(right, bottom) };
			body.fill = QStringLiteral("fill");
			symbol.shapes.push_back(body);
			for (const PinDecl& p : pins)
			{
				const QPointF at(p.position);
				QPointF end = at;
				if (at.y() < top)
					end.setY(top);
				else if (at.y() > bottom)
					end.setY(bottom);
				else if (at.x() < left)
					end.setX(left);
				else if (at.x() > right)
					end.setX(right);
				if (end == at)
					continue;
				SymbolShape lead;
				lead.type = SymbolShape::Type::Line;
				lead.points = { at, end };
				symbol.shapes.push_back(lead);
			}
			SymbolText tag;
			tag.key = QStringLiteral("tag");
			tag.text = QStringLiteral("{tag}");
			tag.position = QPointF(right + 0.5, (top + bottom) / 2);
			tag.anchor = TextAnchor::Left;
			symbol.texts.push_back(tag);
			symbol.bounds = QRectF(QPointF(left, std::min(top, double(minY))), QPointF(right, std::max(bottom, double(maxY)))).adjusted(-0.2, -0.2, 0.2, 0.2);
			return symbol;
		}

		// The resources the image shapes of `symbol` show.
		std::vector<QString> symbolResources(const Symbol& symbol)
		{
			std::vector<QString> resources;
			for (const SymbolShape& shape : symbol.shapes)
				for (const QString& resource : imageResources(shape))
					resources.push_back(resource);
			return resources;
		}

		// The points of a wire whose start (`atStart`) or end moves to `to`; the segment at that end keeps its direction
		// and a bend joins it to the new point.
		std::vector<QPoint> withEndAt(std::vector<QPoint> points, bool atStart, const QPoint& to)
		{
			if (atStart)
				std::reverse(points.begin(), points.end());
			const QPoint old = points.back();
			points.pop_back();
			if (!points.empty())
			{
				const QPoint before = points.back();
				points.push_back(before.y() == old.y() ? QPoint(to.x(), before.y()) : QPoint(before.x(), to.y()));
			}
			points.push_back(to);
			if (atStart)
				std::reverse(points.begin(), points.end());
			return points;
		}

		// Drops repeated points and corners the wire runs straight through.
		std::vector<QPoint> simplified(const std::vector<QPoint>& points)
		{
			std::vector<QPoint> result;
			for (const QPoint& p : points)
			{
				if (!result.empty() && result.back() == p)
					continue;
				if (result.size() >= 2)
				{
					const QPoint& a = result[result.size() - 2];
					const QPoint& b = result.back();
					const bool straightX = a.x() == b.x() && b.x() == p.x() && (b.y() - a.y()) * (p.y() - b.y()) > 0;
					const bool straightY = a.y() == b.y() && b.y() == p.y() && (b.x() - a.x()) * (p.x() - b.x()) > 0;
					if (straightX || straightY)
						result.pop_back();
				}
				result.push_back(p);
			}
			return result;
		}

		// The kind of literal a behaviour reads for a parameter: 0 number, 1 bool, 2 text.
		int literalKind(const ParameterValue& value)
		{
			if (std::holds_alternative<bool>(value))
				return 1;
			if (std::holds_alternative<QString>(value))
				return 2;
			return 0;	// a number or a formula
		}
	}

	bool PinRule::allows(int count) const
	{
		if (evenFrom > 0)
			return count >= evenFrom && count % 2 == 0;
		return std::find(counts.begin(), counts.end(), count) != counts.end();
	}

	QString PinRule::text(bool translated) const
	{
		const auto local = [translated](const char* source) {
			return translated ? QCoreApplication::translate("CircuitSimulator::PinRule", source) : QString::fromLatin1(source);
		};
		if (evenFrom > 0)
			return local(QT_TRANSLATE_NOOP("CircuitSimulator::PinRule", "even, at least %1")).arg(evenFrom);
		if (counts.empty())
			return local(QT_TRANSLATE_NOOP("CircuitSimulator::PinRule", "none"));
		QString text = QString::number(counts.front());
		for (std::size_t k = 1; k + 1 < counts.size(); ++k)
			text += QStringLiteral(", ") + QString::number(counts[k]);
		if (counts.size() > 1)	// "3, 4 or 7"
			text = local(QT_TRANSLATE_NOOP("CircuitSimulator::PinRule", "%1 or %2")).arg(text, QString::number(counts.back()));
		return text;
	}

	std::optional<PinRule> PinRule::fromText(const QString& english)
	{
		const QString text = english.trimmed();
		if (text == QLatin1String("none"))
			return PinRule{};
		const QLatin1String evenPrefix("even, at least ");
		bool ok = false;
		if (text.startsWith(evenPrefix))
		{
			const int from = text.mid(evenPrefix.size()).toInt(&ok);
			return ok && from > 0 ? std::optional<PinRule>(PinRule{ {}, from }) : std::nullopt;
		}
		const QStringList lastSplit = text.split(QStringLiteral(" or "));	// "3, 4 or 7"
		if (lastSplit.size() > 2)
			return std::nullopt;
		QStringList numbers = lastSplit.front().split(QStringLiteral(", "));
		if (lastSplit.size() == 2)
			numbers.append(lastSplit.back());
		else if (numbers.size() != 1)
			return std::nullopt;
		PinRule rule;
		for (const QString& number : numbers)
		{
			rule.counts.push_back(number.toInt(&ok));
			if (!ok)
				return std::nullopt;
		}
		return rule;
	}

	const std::vector<BehaviourInfo>& behaviourInfos()
	{
		static const std::vector<BehaviourInfo> infos = makeBehaviourInfos();
		return infos;
	}

	const BehaviourInfo* behaviourInfo(const QString& key)
	{
		for (const BehaviourInfo& info : behaviourInfos())
			if (info.key == key)
				return &info;
		return nullptr;
	}

	std::optional<PinRule> behaviourPinRule(const Definition& part)
	{
		if (part.kind() != Definition::Kind::Part)
			return std::nullopt;
		const QString& behaviour = part.behaviour;
		if (behaviour == Keys::kContact || behaviour == Keys::kProtection)
			return PinRule{ {}, 2 };
		if (behaviour == Keys::kCoil || behaviour == Keys::kLoad)
			return PinRule{ { 2 }, 0 };
		if (behaviour == Keys::kMotor3)
			return PinRule{ { 3, 4, 7 }, 0 };
		if (behaviour == Keys::kTransformer)
			return PinRule{ { 4, 7 }, 0 };
		if (behaviour == Keys::kEarth)
			return PinRule{ { 1 }, 0 };
		if (behaviour == Keys::kSelector)
			return PinRule{ { 4 }, 0 };
		if (behaviour == Keys::kPassive)
			return PinRule{ { 2, 3 }, 0 };
		if (behaviour == Keys::kInstrument)
			return PinRule{ { 2, 3, 4 }, 0 };
		if (behaviour == Keys::kPowerSupply)
			return PinRule{ { 5 }, 0 };
		if (behaviour == Keys::kTerminal)
			return PinRule{ { 1, 2, 3, 4, 5 }, 0 };
		if (behaviour == Keys::kPort || behaviour == Keys::kFanOut)
			return PinRule{};
		// Logic (T-198): a gate has 1 to 8 inputs (T-234: kMaxInputs) and OUT; a clock OUT and an optional EN; the others one pin.
		if (behaviour == Keys::kGate)
			return PinRule{ { 2, 3, 4, 5, 6, 7, 8, 9 }, 0 };
		if (behaviour == Keys::kClock)
			return PinRule{ { 1, 2 }, 0 };
		if (behaviour == Keys::kConstant || behaviour == Keys::kLogicSwitch || behaviour == Keys::kIndicator || behaviour == Keys::kDisplay)
			return PinRule{ { 1 }, 0 };
		// Bridges (T-200): two electrical pins and the logic pin (di, relay, ai, ao), three and the logic pin (do).
		if (behaviour == Keys::kBridge)
			return PinRule{ { 3, 4 }, 0 };
		// IEC blocks (T-199): the inputs and the outputs of their kind.
		if (behaviour == Keys::kTimer || behaviour == Keys::kFlipFlop || behaviour == Keys::kCompare || behaviour == Keys::kArithmetic)
			return PinRule{ { 3 }, 0 };
		if (behaviour == Keys::kCounter)
			return PinRule{ { 4 }, 0 };
		if (behaviour == Keys::kEdge || behaviour == Keys::kConvert)
			return PinRule{ { 2 }, 0 };
		if (behaviour == Keys::kSource)
		{
			// The behaviour reads `kind` with dc as its fallback; an instance cannot change it unless it is editable.
			const ParameterDecl* kind = part.parameter(Keys::kKind);
			const QString* text = kind ? std::get_if<QString>(&kind->defaultValue) : nullptr;
			const QString value = text ? *text : Keys::kDc;
			if (value == Keys::kAc3)
				return PinRule{ { 5 }, 0 };
			if (value == Keys::kAc1)
				return PinRule{ { 3 }, 0 };
			if (value == Keys::kDc)
				return PinRule{ { 2 }, 0 };
			if (value == Keys::kPoint)
				return PinRule{ { 1 }, 0 };	// signal source (T-219)
		}
		return std::nullopt;
	}

	QUuid newPart(Transaction& transaction, const QString& name, const QString& behaviour, const Definition* from)
	{
		Definition part(Definition::Kind::Part);
		if (from)
		{
			if (from->kind() != Definition::Kind::Part)
			{
				transaction.refuse(QStringLiteral("edit.notPart"), { idText(from->id()) });
				return QUuid();
			}
			part = from->withId(QUuid::createUuid());
			part.origin = {};
			part.changeNotes.clear();
			part.revision = 1;
			part.variantOf = QUuid();	// a copy is a part of its own, not a member of the contact family (T-162)
		}
		else
		{
			const BehaviourInfo* info = behaviourInfo(behaviour);
			if (!info || !info->authorable)
			{
				transaction.refuse(QStringLiteral("edit.unknownBehaviour"), { behaviour });
				return QUuid();
			}
			part.behaviour = info->key;
			part.parameters = info->parameters;
			part.actions = info->actions;
			part.tagLetter = info->tagLetter;
			part.drives = info->drives;
			for (const PinDecl& p : info->pins)
				part.addPin(p);
			part.symbols[kStandardIec] = defaultSymbol(info->pins);
		}
		part.name = { { QStringLiteral("en"), name } };
		part.category = QStringLiteral("custom");
		part.categoryName = texts(u"Custom", u"Eigene");
		if (!transaction.addDefinition(part))
		{
			transaction.refuse(QStringLiteral("edit.refused"), { QStringLiteral("part.new") });
			return QUuid();
		}
		return part.id();
	}

	bool setSymbol(Transaction& transaction, const QUuid& definition, const QString& standard, const std::optional<Symbol>& symbol)
	{
		const Definition* current = changeable(transaction, definition);
		if (!current)
			return false;
		if (!symbol)
		{
			if (current->kind() == Definition::Kind::Part && standard == kStandardIec)
			{
				transaction.refuse(QStringLiteral("edit.badSymbol"), { QStringLiteral("/") });
				return false;
			}
		}
		else
		{
			std::set<QString> keys;
			for (std::size_t k = 0; k < symbol->texts.size(); ++k)
				if (symbol->texts[k].key.isEmpty() || !keys.insert(symbol->texts[k].key).second)
				{
					transaction.refuse(QStringLiteral("edit.badSymbol"), { QStringLiteral("/texts/%1/key").arg(k) });
					return false;
				}
			for (const QString& resource : symbolResources(*symbol))
				if (std::none_of(current->resources.begin(), current->resources.end(), [&resource](const Resource& r) { return r.id == resource; }))
				{
					transaction.refuse(QStringLiteral("edit.unknownResource"), { resource });
					return false;
				}
		}
		std::vector<QString> before;
		if (const auto old = current->symbols.find(standard); old != current->symbols.end())
			before = symbolResources(old->second);
		Definition* target = transaction.edit(definition);
		if (symbol)
			target->symbols[standard] = *symbol;
		else
			target->symbols.erase(standard);
		for (const QString& resource : before)
			dropUnusedResource(*target, resource);
		return true;
	}

	bool setPins(Transaction& transaction, const QUuid& part, const std::vector<std::pair<Id, PinDecl>>& pins)
	{
		const Definition* current = changeablePart(transaction, part);
		if (!current)
			return false;
		std::set<Id> ids;
		std::set<std::pair<int, int>> positions;
		for (const auto& [id, p] : pins)
		{
			if (id != 0 && (!current->pin(id) || !ids.insert(id).second))
			{
				transaction.refuse(QStringLiteral("edit.unknownElement"), { QString::number(id) });
				return false;
			}
			if (!positions.insert({ p.position.x(), p.position.y() }).second)
			{
				transaction.refuse(QStringLiteral("edit.pinPositionTaken"), { QString::number(p.position.x()), QString::number(p.position.y()) });
				return false;
			}
			if (!p.busType.isEmpty() && !transaction.project().busType(QUuid::fromString(p.busType)))
			{
				transaction.refuse(QStringLiteral("edit.unknownBusType"), { p.busType });
				return false;
			}
		}
		if (const std::optional<PinRule> rule = behaviourPinRule(*current); rule && !rule->allows(int(pins.size())))
		{
			transaction.refuse(QStringLiteral("edit.badPinCount"), { current->behaviour, QString::number(pins.size()), rule->text(false) });
			return false;
		}

		// Where each pin was and is now, relative to the symbol origin.
		std::map<Id, PinDecl> before;
		for (const PinDecl& p : pinsOf(transaction.project(), *current))
			before[p.id()] = p;
		Definition* target = transaction.edit(part);
		if (!target->setPins(pins))
		{
			transaction.refuse(QStringLiteral("edit.refused"), { QStringLiteral("part.setPins") });
			return false;
		}
		std::map<Id, std::pair<PinDecl, PinDecl>> moved;	// pin id -> (before, after)
		std::set<Id> removed;
		for (const auto& [id, old] : before)
		{
			const PinDecl* now = target->pin(id);
			if (!now)
				removed.insert(id);
			else if (now->position != old.position)
				moved[id] = { old, *now };
		}
		if (moved.empty() && removed.empty())
			return true;

		// The blocks that place the part follow: wire ends on moved pins go along, overrides of removed pins go.
		std::vector<QUuid> holders;
		for (const auto& [id, definition] : transaction.project().definitions())
		{
			if (definition.kind() != Definition::Kind::Block || definition.readOnly())
				continue;
			for (const Sheet& sheet : definition.sheets())
				if (std::any_of(sheet.instances().begin(), sheet.instances().end(), [&part](const Instance& i) { return i.definition == part; }))
				{
					holders.push_back(id);
					break;
				}
		}
		for (const QUuid& holder : holders)
		{
			Definition* block = transaction.edit(holder);
			for (const Sheet& sheet : block->sheets())
			{
				std::vector<std::pair<QPoint, QPoint>> moves;	// from -> to on this sheet
				std::vector<Id> placing;
				for (const Instance& instance : sheet.instances())
				{
					if (instance.definition != part)
						continue;
					placing.push_back(instance.id());
					for (const auto& [id, change] : moved)
						moves.emplace_back(instance.pinPosition(change.first), instance.pinPosition(change.second));
				}
				std::vector<std::pair<Id, std::vector<QPoint>>> rerouted;
				for (const Wire& wire : sheet.wires())
				{
					if (wire.points.size() < 2)
						continue;
					const auto targetOf = [&moves](const QPoint& point) -> std::optional<QPoint> {
						for (const auto& [from, to] : moves)
							if (from == point)
								return to;
						return std::nullopt;
					};
					const std::optional<QPoint> start = targetOf(wire.points.front());
					const std::optional<QPoint> end = targetOf(wire.points.back());
					if (!start && !end)
						continue;
					std::vector<QPoint> points = wire.points;
					if (start)
						points = withEndAt(points, true, *start);
					if (end)
						points = withEndAt(points, false, *end);
					points = simplified(points);
					if (points.size() >= 2)
						rerouted.emplace_back(wire.id(), std::move(points));
				}
				for (auto& [id, points] : rerouted)
					block->wire(id)->points = std::move(points);
				for (const Id id : placing)
				{
					Instance* instance = block->instance(id);
					std::map<Id, QString> overrides = instance->terminalOverrides();
					for (const Id pinId : removed)
						overrides.erase(pinId);
					if (overrides != instance->terminalOverrides())
						instance->restoreTerminalOverrides(overrides);
				}
			}
			normalizeWires(transaction.project(), *block);	// segment form (T-129)
		}
		return true;
	}

	bool setDefinitionParameters(Transaction& transaction, const QUuid& definition, const std::vector<ParameterDecl>& parameters)
	{
		const Definition* current = changeable(transaction, definition);
		if (!current)
			return false;
		if (current->kind() == Definition::Kind::Block)
			return setBlockParameters(transaction, definition, parameters);

		// The checks of setBlockParameters (edit/Operations.h), then those of the behaviour.
		const BehaviourInfo* info = behaviourInfo(current->behaviour);
		std::set<QString> keys;
		for (const ParameterDecl& decl : parameters)
		{
			if (!isFormulaName(decl.key))
			{
				transaction.refuse(QStringLiteral("edit.badParameterKey"), { decl.key });
				return false;
			}
			if (!keys.insert(decl.key).second)
			{
				transaction.refuse(QStringLiteral("edit.duplicateParameterKey"), { decl.key });
				return false;
			}
			const ParameterValue& value = decl.defaultValue;
			bool kindFits = false;
			switch (parameterType(decl))
			{
			case ParameterType::Number:
			case ParameterType::Integer:
				kindFits = std::holds_alternative<double>(value) || std::holds_alternative<Formula>(value);
				break;
			case ParameterType::Boolean:
				kindFits = std::holds_alternative<bool>(value);
				break;
			case ParameterType::Text:
				kindFits = std::holds_alternative<QString>(value);
				break;
			case ParameterType::Choice:
				kindFits = !std::holds_alternative<Formula>(value);
				break;
			}
			if (!kindFits || !parameterValueFits(decl, value))
			{
				transaction.refuse(QStringLiteral("edit.badParameterValue"), { decl.key, valueText(value) });
				return false;
			}
			FormulaError error;
			if (const Formula* formula = std::get_if<Formula>(&value); formula && !FormulaExpression::parse(formula->text, &error))
			{
				transaction.refuse(QStringLiteral("edit.badFormula"), { decl.key, valueText(value), QString::number(error.position + 2), error.text });
				return false;
			}
			if (decl.minimum && decl.maximum && *decl.minimum > *decl.maximum)
			{
				transaction.refuse(QStringLiteral("edit.badParameterRange"), { decl.key, QString::number(*decl.minimum), QString::number(*decl.maximum) });
				return false;
			}
			// A colour parameter (T-163) is read by the symbol, not the behaviour: any part may declare one.
			if (decl.format == kColourFormat)
			{
				const QString* colour = std::get_if<QString>(&value);
				if (!colour || !isColourValue(*colour))
				{
					transaction.refuse(QStringLiteral("edit.badColour"), { decl.key, valueText(value) });
					return false;
				}
				continue;
			}
			if (info)
			{
				const auto read = std::find_if(info->parameters.begin(), info->parameters.end(), [&decl](const ParameterDecl& own) { return own.key == decl.key; });
				if (read == info->parameters.end() || literalKind(read->defaultValue) != literalKind(value))
				{
					transaction.refuse(QStringLiteral("edit.behaviourParameter"), { decl.key, current->behaviour });
					return false;
				}
			}
		}
		Definition changed = *current;
		changed.parameters = parameters;
		const std::optional<PinRule> ruleBefore = behaviourPinRule(*current);
		const std::optional<PinRule> ruleAfter = behaviourPinRule(changed);
		const int count = int(pinsOf(transaction.project(), *current).size());
		if (ruleAfter && !ruleAfter->allows(count) && !(ruleBefore && !ruleBefore->allows(count)))
		{
			transaction.refuse(QStringLiteral("edit.badPinCount"), { current->behaviour, QString::number(count), ruleAfter->text(false) });
			return false;
		}
		transaction.edit(definition)->parameters = parameters;	// instance values stay, also orphans
		return true;
	}

	bool setDefinitionActions(Transaction& transaction, const QUuid& part, const std::vector<ActionDecl>& actions)
	{
		const Definition* current = changeablePart(transaction, part);
		if (!current)
			return false;
		const BehaviourInfo* info = behaviourInfo(current->behaviour);
		std::set<QString> keys;
		for (const ActionDecl& decl : actions)
		{
			const bool foreign = info && std::none_of(info->actions.begin(), info->actions.end(), [&decl](const ActionDecl& own) { return own.key == decl.key; });
			if (foreign || decl.key.isEmpty() || !keys.insert(decl.key).second)
			{
				transaction.refuse(QStringLiteral("edit.behaviourAction"), { decl.key, current->behaviour });
				return false;
			}
		}
		const bool drivesAction = std::any_of(current->actions.begin(), current->actions.end(), [current](const ActionDecl& a) { return a.key == current->drives; });
		if (!current->drives.isEmpty() && drivesAction && !keys.count(current->drives))
		{
			transaction.refuse(QStringLiteral("edit.badDrives"), { current->drives });
			return false;
		}
		transaction.edit(part)->actions = actions;
		return true;
	}

	bool setDefinitionInfo(Transaction& transaction, const QUuid& definition, const DefinitionInfo& info)
	{
		const Definition* current = changeable(transaction, definition);
		if (!current)
			return false;
		if (info.drives && current->kind() != Definition::Kind::Part)
		{
			transaction.refuse(QStringLiteral("edit.notPart"), { idText(definition) });
			return false;
		}
		Definition* target = transaction.edit(definition);
		if (info.name)
			target->name = *info.name;
		if (info.description)
			target->description = *info.description;
		if (info.category)
			target->category = *info.category;
		if (info.categoryName)
			target->categoryName = *info.categoryName;
		if (info.tagLetter)
			target->tagLetter = *info.tagLetter;
		if (info.drives)
			target->drives = *info.drives;
		return true;
	}
}
