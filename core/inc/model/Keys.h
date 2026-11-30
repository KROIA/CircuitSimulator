// @file Keys.h
// @brief Keys of behaviours, parameters, actions, signals and commands shared by the code and the standard library.
//
// The texts are file data (02 sections 1, 4, 5): changing one breaks saved projects.
#pragma once

#include <QString>

namespace CircuitSimulator
{
	namespace Keys
	{
		// Behaviours (02 section 1).
		inline const QString kSource = QStringLiteral("Source");
		inline const QString kEarth = QStringLiteral("Earth");
		inline const QString kTransformer = QStringLiteral("Transformer");
		inline const QString kContact = QStringLiteral("Contact");
		inline const QString kCoil = QStringLiteral("Coil");
		inline const QString kLoad = QStringLiteral("Load");
		inline const QString kMotor3 = QStringLiteral("Motor3");
		inline const QString kSelector = QStringLiteral("Selector");	// selector switch 0-I-II (T-164): pole k closed in position k
		inline const QString kTerminal = QStringLiteral("Terminal");	// terminal, socket outlet (T-164): pins are connection points
		inline const QString kProtection = QStringLiteral("Protection");	// MCB, motor protection switch (T-165), fuse, RCD, overload relay (T-171)
		inline const QString kPort = QStringLiteral("Port");	// block port (01 rule 5): its instances are the block's pins
		inline const QString kFanOut = QStringLiteral("FanOut");	// generated per bus type (T-079): bus pin and member pins
		inline const QString kPassive = QStringLiteral("Passive");	// resistor, inductor, capacitor, potentiometer, rheostat (T-175)
		inline const QString kInstrument = QStringLiteral("Instrument");	// voltmeter, ammeter, wattmeter, multimeter (T-178)
		inline const QString kPowerSupply = QStringLiteral("PowerSupply");	// behavioural power supply, AC in, DC out (T-179)
		// Logic gate (M6, T-196/T-197): kind kAnd, kOr, kXor, kNot, kNand or kNor over its inputs; output pin OUT.
		inline const QString kGate = QStringLiteral("Gate");
		// Clock generator (T-197): output OUT high for `duty` of every `period` while its input EN (when it has one) is 1.
		inline const QString kClock = QStringLiteral("Clock");
		// Operating and display parts of the logic domain (T-198, D-065 Q4): a constant value (kDataType, kValue), a logic
		// switch or button (switchManual, kInitialState), an indicator (signal kOn) and a numeric display (signal kValue).
		inline const QString kConstant = QStringLiteral("Constant");
		inline const QString kLogicSwitch = QStringLiteral("LogicSwitch");
		inline const QString kIndicator = QStringLiteral("Indicator");
		inline const QString kDisplay = QStringLiteral("Display");
		// Electrical <-> logic bridge (T-200, D-065 Q8): kind kDi, kDo, kRelay, kAi or kAo; its electrical pins first, its
		// logic pin last (OUT of an input, IN of an output).
		inline const QString kBridge = QStringLiteral("Bridge");
		// IEC 61131-3 function blocks (T-199, D-065 Q2/Q4): timer (kind kTon, kTof, kTp; IN -> Q, ET), counter (kCtu: CU, R;
		// kCtd: CD, LD -> Q, CV), flip-flop (kSr: S1, R; kRs: S, R1 -> Q1), edge detector (kRising, kFalling; CLK -> Q),
		// comparison (kGt ... kLt; IN1, IN2 -> OUT), arithmetic (kAdd ... kDiv; IN1, IN2 -> OUT) and type conversion
		// (kBoolToInt, kIntToReal, kRealToInt; IN -> OUT). Inputs first, outputs in this order.
		inline const QString kTimer = QStringLiteral("Timer");
		inline const QString kCounter = QStringLiteral("Counter");
		inline const QString kFlipFlop = QStringLiteral("FlipFlop");
		inline const QString kEdge = QStringLiteral("Edge");
		inline const QString kCompare = QStringLiteral("Compare");
		inline const QString kArithmetic = QStringLiteral("Arithmetic");
		inline const QString kConvert = QStringLiteral("Convert");

		// Parameters and their choice values. Values are in the base unit (V, A, W, ohm, s); thresholds are
		// fractions of the rated voltage.
		inline const QString kKind = QStringLiteral("kind");	// Source: kDc, kAc1, kAc3, kPoint
		inline const QString kDc = QStringLiteral("dc");
		inline const QString kAc1 = QStringLiteral("ac1");
		inline const QString kAc3 = QStringLiteral("ac3");
		// Source kind of the signal source (T-219): one pin that carries `potential`, one of the kPotential... values.
		inline const QString kPoint = QStringLiteral("point");
		inline const QString kPotential = QStringLiteral("potential");
		inline const QString kPotentialL1 = QStringLiteral("L1");
		inline const QString kPotentialL2 = QStringLiteral("L2");
		inline const QString kPotentialL3 = QStringLiteral("L3");
		inline const QString kPotentialN = QStringLiteral("N");
		inline const QString kPotentialPE = QStringLiteral("PE");
		inline const QString kPotentialLPlus = QStringLiteral("L+");
		inline const QString kPotentialM = QStringLiteral("M");
		inline const QString kDcVoltage = QStringLiteral("dcVoltage");	// Source kPoint: V of L+ (T-219)
		inline const QString kVoltage = QStringLiteral("voltage");	// Source kPoint: the phase voltage to N of L1..L3
		inline const QString kFrequency = QStringLiteral("frequency");	// Source kAc1, kAc3, kPoint: Hz (T-175)
		inline const QString kShortCircuitLimit = QStringLiteral("shortCircuitLimit");
		inline const QString kTripDelay = QStringLiteral("tripDelay");	// s an over-current lasts before the source trips
		inline const QString kPrimaryVoltage = QStringLiteral("primaryVoltage");
		inline const QString kSecondaryVoltage = QStringLiteral("secondaryVoltage");
		inline const QString kNormallyOpen = QStringLiteral("normallyOpen");
		// Contact (T-221): the contacts of a contact list, "no,nc,...", one per pole; a hidden parameter of withContacts()
		inline const QString kContactTypes = QStringLiteral("contactTypes");
		inline const QString kRatedVoltage = QStringLiteral("ratedVoltage");
		inline const QString kPower = QStringLiteral("power");
		inline const QString kTiming = QStringLiteral("timing");	// Coil: kNoTiming, kOnDelay, kOffDelay
		inline const QString kNoTiming = QStringLiteral("none");
		inline const QString kOnDelay = QStringLiteral("on-delay");
		inline const QString kOffDelay = QStringLiteral("off-delay");
		inline const QString kPreset = QStringLiteral("preset");
		inline const QString kPullInThreshold = QStringLiteral("pullInThreshold");
		inline const QString kDropOutThreshold = QStringLiteral("dropOutThreshold");
		inline const QString kPullInDelay = QStringLiteral("pullInDelay");
		inline const QString kDropOutDelay = QStringLiteral("dropOutDelay");
		inline const QString kWindingResistance = QStringLiteral("windingResistance");	// Motor3 without rated data (before T-165)
		// Motor3 rated data (T-165, D-060 Q2): delta voltage and line current, star voltage, power (W), cos phi, load share.
		inline const QString kStarVoltage = QStringLiteral("starVoltage");
		inline const QString kRatedCurrent = QStringLiteral("ratedCurrent");	// also Protection kMcb: In
		inline const QString kRatedPower = QStringLiteral("ratedPower");
		inline const QString kCosPhi = QStringLiteral("cosPhi");
		inline const QString kLoadFactor = QStringLiteral("load");	// also the PowerSupply signal: output current / rated current, 0..1
		// Protection (T-165): kind kMcb or kMps; the trip model's constants (D-060 Q1).
		inline const QString kMcb = QStringLiteral("mcb");
		inline const QString kMps = QStringLiteral("mps");
		inline const QString kCurrentSetting = QStringLiteral("currentSetting");	// kMps: Ir
		inline const QString kCurve = QStringLiteral("curve");	// kMcb: kCurveB, kCurveC
		inline const QString kCurveB = QStringLiteral("B");
		inline const QString kCurveC = QStringLiteral("C");
		inline const QString kTimeConstant = QStringLiteral("timeConstant");	// kMcb: s of the thermal release
		inline const QString kTripClass = QStringLiteral("tripClass");	// kMps: time constant 24 s x class
		inline const QString kTripRatio = QStringLiteral("tripRatio");	// thermal trip at this multiple of the setting
		inline const QString kMagneticTrip = QStringLiteral("magneticTrip");	// kMps: magnetic trip at this multiple of Ir
		// Protection (T-171, D-060 Q1/Q3): kinds kFuse (gG fuse link), kRcd (residual current device), kOverload (thermal
		// overload relay); the RCD trips at kResidualCurrent (A) held for kTripDelay.
		inline const QString kFuse = QStringLiteral("fuse");
		inline const QString kRcd = QStringLiteral("rcd");
		inline const QString kOverload = QStringLiteral("overload");
		inline const QString kResidualCurrent = QStringLiteral("residualCurrent");	// kRcd: rated residual current I delta n (A)
		// Passive (T-175): kind kResistor, kInductor, kCapacitor or kPotentiometer (a potentiometer with two pins is a
		// rheostat); resistance (ohm; an inductor's series resistance), inductance (H), capacitance (F).
		inline const QString kResistor = QStringLiteral("resistor");
		inline const QString kInductor = QStringLiteral("inductor");
		inline const QString kCapacitor = QStringLiteral("capacitor");
		inline const QString kPotentiometer = QStringLiteral("potentiometer");
		inline const QString kResistance = QStringLiteral("resistance");
		inline const QString kInductance = QStringLiteral("inductance");
		inline const QString kCapacitance = QStringLiteral("capacitance");
		// Instrument (T-178): kind kVoltmeter, kAmmeter, kWattmeter or kMultimeter; a multimeter's kMode is a number
		// (0 V DC, 1 V AC, 2 A, 3 ohm, 4 continuity), tunable.
		inline const QString kVoltmeter = QStringLiteral("voltmeter");
		inline const QString kAmmeter = QStringLiteral("ammeter");
		inline const QString kWattmeter = QStringLiteral("wattmeter");
		inline const QString kMultimeter = QStringLiteral("multimeter");
		// PowerSupply (T-179, D-060 Q10): rated input voltage (V; on from kPullInThreshold of it, off below
		// kDropOutThreshold), output kRatedVoltage and kRatedCurrent, efficiency (0..1).
		inline const QString kInputVoltage = QStringLiteral("inputVoltage");
		inline const QString kEfficiency = QStringLiteral("efficiency");
		// Port: the pin's name, direction (kIn, kOut, kBidir), domain (kElectrical, ...) and bus type (empty = none).
		inline const QString kName = QStringLiteral("name");
		inline const QString kDirection = QStringLiteral("direction");
		inline const QString kIn = QStringLiteral("in");
		inline const QString kOut = QStringLiteral("out");
		inline const QString kBidir = QStringLiteral("bidir");
		inline const QString kDomain = QStringLiteral("domain");
		inline const QString kBusType = QStringLiteral("busType");
		// Signal type of a logic pin or port (T-196, D-065 Q2): kBit (default), kInt (32-bit signed) or kReal (double).
		inline const QString kSignalType = QStringLiteral("signalType");
		inline const QString kBit = QStringLiteral("bit");
		inline const QString kInt = QStringLiteral("int");
		inline const QString kReal = QStringLiteral("real");
		// Gate kinds (T-197, D-065 Q2): AND, OR, XOR over all inputs, NOT of its input (more inputs: NOR), NAND, NOR.
		inline const QString kAnd = QStringLiteral("and");
		inline const QString kOr = QStringLiteral("or");
		inline const QString kXor = QStringLiteral("xor");
		inline const QString kNot = QStringLiteral("not");
		inline const QString kNand = QStringLiteral("nand");
		inline const QString kNor = QStringLiteral("nor");
		// Clock (T-197): period (s) and duty (share of the period the output is high, 0..1), counted in whole steps.
		inline const QString kPeriod = QStringLiteral("period");
		inline const QString kDuty = QStringLiteral("duty");
		// Constant (T-198): the type of its output (kBit, kInt, kReal) and its value (kValue, tunable; a bit is 1 when not 0).
		// LogicSwitch: the output with switchManual off. Display: digits after the decimal point and the unit (kUnit).
		inline const QString kDataType = QStringLiteral("dataType");
		inline const QString kInitialState = QStringLiteral("initialState");
		inline const QString kDecimals = QStringLiteral("decimals");
		// Bridge (T-200): kinds digital input, digital output (high-side), relay output, analog input and output 0-10 V. A
		// digital input is 1 from kHighThreshold (V) and 0 at kLowThreshold, holding in between, through its kResistance
		// (ohm, also the analog input's); a digital output switches off above kRatedCurrent; a relay output closes its
		// contact after kPullInDelay and opens it after kDropOutDelay; the analog parts map 0..10 V to kScaleMin..kScaleMax.
		inline const QString kDi = QStringLiteral("di");
		inline const QString kDo = QStringLiteral("do");
		inline const QString kRelay = QStringLiteral("relay");
		inline const QString kAi = QStringLiteral("ai");
		inline const QString kAo = QStringLiteral("ao");
		inline const QString kHighThreshold = QStringLiteral("highThreshold");
		inline const QString kLowThreshold = QStringLiteral("lowThreshold");
		inline const QString kScaleMin = QStringLiteral("scaleMin");
		inline const QString kScaleMax = QStringLiteral("scaleMax");
		// IEC blocks (T-199): their kinds; the timer's PT (s) and the counter's PV are kPreset (tunable); a real EQ or NE
		// comparison counts a difference up to kTolerance as equal; a flip-flop starts with Q1 = kInitialState.
		inline const QString kTon = QStringLiteral("ton");
		inline const QString kTof = QStringLiteral("tof");
		inline const QString kTp = QStringLiteral("tp");
		inline const QString kCtu = QStringLiteral("ctu");
		inline const QString kCtd = QStringLiteral("ctd");
		inline const QString kSr = QStringLiteral("sr");
		inline const QString kRs = QStringLiteral("rs");
		inline const QString kRising = QStringLiteral("rising");
		inline const QString kFalling = QStringLiteral("falling");
		inline const QString kGt = QStringLiteral("gt");
		inline const QString kGe = QStringLiteral("ge");
		inline const QString kEq = QStringLiteral("eq");
		inline const QString kNe = QStringLiteral("ne");
		inline const QString kLe = QStringLiteral("le");
		inline const QString kLt = QStringLiteral("lt");
		inline const QString kAdd = QStringLiteral("add");
		inline const QString kSub = QStringLiteral("sub");
		inline const QString kMul = QStringLiteral("mul");
		inline const QString kDiv = QStringLiteral("div");
		inline const QString kBoolToInt = QStringLiteral("boolToInt");
		inline const QString kIntToReal = QStringLiteral("intToReal");
		inline const QString kRealToInt = QStringLiteral("realToInt");
		inline const QString kTolerance = QStringLiteral("tolerance");

		// Domains of pins (01): electrical is the default.
		inline const QString kElectrical = QStringLiteral("electrical");
		inline const QString kLogic = QStringLiteral("logic");

		// Actions (02 section 4).
		inline const QString kReset = QStringLiteral("reset");	// also Protection kOverload: resets the relay after a trip
		inline const QString kReplace = QStringLiteral("replace");	// Protection kFuse: new fuse links for the blown ones (T-171)
		inline const QString kTest = QStringLiteral("test");	// Protection kRcd: the test button (T-171)
		inline const QString kSwitch = QStringLiteral("switch");
		inline const QString kSwitchManual = QStringLiteral("switchManual");
		// Selector (T-164): select0, select1, select2 select that position on a rising edge; switchManual steps on.
		inline const QString kSelect0 = QStringLiteral("select0");
		inline const QString kSelect1 = QStringLiteral("select1");
		inline const QString kSelect2 = QStringLiteral("select2");

		// Signals (02 section 1).
		inline const QString kTripped = QStringLiteral("tripped");
		inline const QString kClosed = QStringLiteral("closed");
		inline const QString kOn = QStringLiteral("on");
		inline const QString kOutput = QStringLiteral("output");
		inline const QString kProgress = QStringLiteral("progress");
		inline const QString kWarning = QStringLiteral("warning");
		inline const QString kSpeed = QStringLiteral("speed");
		inline const QString kMode = QStringLiteral("mode");	// Motor3: kStar, kDelta, or empty when not running
		inline const QString kStar = QStringLiteral("star");
		inline const QString kDelta = QStringLiteral("delta");
		inline const QString kPosition = QStringLiteral("position");	// Selector: 0, 1, 2, ...; Passive kPotentiometer: the wiper's travel from pin 1 (analog action, T-175)
		inline const QString kCurrent = QStringLiteral("current");	// Motor3, Protection: largest line or pole current (A, RMS); PowerSupply: output current (A)
		inline const QString kThermal = QStringLiteral("thermal");	// Protection: heat, 0..1 of the trip level; also a cause
		inline const QString kCause = QStringLiteral("cause");	// Protection: kThermal, kMagnetic, kResidual, kBlown, or empty
		inline const QString kMagnetic = QStringLiteral("magnetic");
		inline const QString kResidual = QStringLiteral("residual");	// Protection: residual current (A, RMS; kRcd); also a cause
		inline const QString kValue = QStringLiteral("value");	// Instrument: the reading (a number; "OL" over range, "" none)
		inline const QString kUnit = QStringLiteral("unit");	// Instrument: the reading's unit (V, A, W, ohm sign)
		inline const QString kContinuity = QStringLiteral("continuity");	// Instrument kMultimeter: below 50 ohm in mode continuity
		inline const QString kBlown = QStringLiteral("blown");	// Protection: blown fuse links, bit k for pole k + 1 (kFuse); also a cause

		// The one device command for now (02 section 5).
		inline const QString kActuated = QStringLiteral("actuated");
	}
}
