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
		inline const QString kProtection = QStringLiteral("Protection");	// MCB, motor protection switch (T-165): kind kMcb, kMps
		inline const QString kPort = QStringLiteral("Port");	// block port (01 rule 5): its instances are the block's pins
		inline const QString kFanOut = QStringLiteral("FanOut");	// generated per bus type (T-079): bus pin and member pins

		// Parameters and their choice values. Values are in the base unit (V, A, W, ohm, s); thresholds are
		// fractions of the rated voltage.
		inline const QString kKind = QStringLiteral("kind");	// Source: kDc, kAc1, kAc3
		inline const QString kDc = QStringLiteral("dc");
		inline const QString kAc1 = QStringLiteral("ac1");
		inline const QString kAc3 = QStringLiteral("ac3");
		inline const QString kVoltage = QStringLiteral("voltage");
		inline const QString kShortCircuitLimit = QStringLiteral("shortCircuitLimit");
		inline const QString kTripDelay = QStringLiteral("tripDelay");	// s an over-current lasts before the source trips
		inline const QString kPrimaryVoltage = QStringLiteral("primaryVoltage");
		inline const QString kSecondaryVoltage = QStringLiteral("secondaryVoltage");
		inline const QString kNormallyOpen = QStringLiteral("normallyOpen");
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
		inline const QString kLoadFactor = QStringLiteral("load");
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
		// Port: the pin's name, direction (kIn, kOut, kBidir), domain (kElectrical, ...) and bus type (empty = none).
		inline const QString kName = QStringLiteral("name");
		inline const QString kDirection = QStringLiteral("direction");
		inline const QString kIn = QStringLiteral("in");
		inline const QString kOut = QStringLiteral("out");
		inline const QString kBidir = QStringLiteral("bidir");
		inline const QString kDomain = QStringLiteral("domain");
		inline const QString kBusType = QStringLiteral("busType");

		// Domains of pins (01): electrical is the default.
		inline const QString kElectrical = QStringLiteral("electrical");

		// Actions (02 section 4).
		inline const QString kReset = QStringLiteral("reset");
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
		inline const QString kPosition = QStringLiteral("position");	// Selector: 0, 1, 2, ...
		inline const QString kCurrent = QStringLiteral("current");	// Motor3, Protection: largest line or pole current (A, RMS)
		inline const QString kThermal = QStringLiteral("thermal");	// Protection: heat, 0..1 of the trip level; also a cause
		inline const QString kCause = QStringLiteral("cause");	// Protection: kThermal, kMagnetic, or empty when not tripped
		inline const QString kMagnetic = QStringLiteral("magnetic");

		// The one device command for now (02 section 5).
		inline const QString kActuated = QStringLiteral("actuated");
	}
}
