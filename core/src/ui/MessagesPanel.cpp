// @file MessagesPanel.cpp
// @brief MessagesPanel: diagnostics table, message texts, location texts, source filter and jump to the location.
#include "ui/MessagesPanel.h"
#include "commands/StimulusFile.h"
#include "edit/PartOperations.h"
#include "ui/SheetView.h"
#include "ui/Translations.h"
#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QKeyEvent>
#include <algorithm>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QStyle>
#include <QTableWidget>
#include <QToolButton>
#include <QVBoxLayout>

namespace CircuitSimulator
{
	namespace
	{
		enum Column
		{
			SeverityColumn,
			MessageColumn,
			LocationColumn,
			SourceColumn,
			ColumnCount
		};

		struct MessageEntry
		{
			const char* code;
			const char* text;	// %1, %2, ... are the diagnostic's arguments
		};

		// English source texts, translated in MessagesPanel's context.
		const MessageEntry kMessages[] = {
			{ "erc.unconnectedPin", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Pin %1 is not connected.") },
			// %3 is the net ("X1:N"); the coordinates %1, %2 stay in the arguments for scripts (I-009).
			{ "erc.danglingWireEnd", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "A wire end of net %3 is not connected.") },
			{ "erc.requiredActionWithoutSource",
			  QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Action \"%1\" has no source: bind the part to a device or give it a source.") },
			{ "erc.deviceSourceNotLinked",	// T-215
			  QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Action \"%1\" follows a linked device, but the part is not linked to one: bind it to a device or choose another source.") },
			{ "erc.deviceWithoutDriver", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Nothing drives device %1 (no coil or drive).") },
			{ "erc.duplicateTag", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Tag %1 is used by more than one device.") },
			{ "erc.multipleDrivers", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Device %1 is driven by more than one part.") },
			{ "compile.missingDefinition", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The definition %1 is missing.") },
			{ "compile.unknownBehaviour", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Unknown behaviour \"%1\".") },
			{ "compile.unknownDefinitionKind",
			  QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Unknown definition kind \"%1\": the part is kept, but this version cannot simulate it.") },
			{ "compile.recursiveDefinition", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The block %1 contains itself.") },
			{ "runtime.overvoltage", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Overvoltage: %1 V at a rating of %2 V.") },
			{ "runtime.motorOverload", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Motor overload: %1 A at a rated current of %2 A.") },
			{ "runtime.ohmmeterLive", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Ohmmeter on a live circuit: %1 V on its terminals. Resistance and continuity are measured only with the circuit de-energized.") },	// T-178
			{ "runtime.supplyOverload", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Power supply overload: the load would draw %1 A at a rated current of %2 A. The output limits the current to the rated current, so its voltage drops.") },	// T-179
			{ "runtime.fuseBlown", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Fuse blown (%1 A at a rated current of %2 A): replace it to switch on again.") },
			{ "runtime.shortCircuit", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Short circuit: %1 A over the limit of %2 A; the source tripped.") },
			{ "runtime.singular", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The circuit has no unique solution.") },
			{ "runtime.noConvergence", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The solver did not converge.") },
			{ "command.unknown", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Unknown command %1.") },
			{ "command.disabled", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "%1 is not available now.") },
			{ "command.missingArgument", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "%1: the argument %2 is missing.") },
			{ "command.unknownArgument", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "%1: unknown argument %2.") },
			{ "command.badArgument", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "%1: the value of %2 is not valid.") },
			{ "file.notJson", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Not a project file (%1: %2).") },
			{ "file.wrongFormat", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Wrong file format at %1: %2.") },
			{ "file.newerVersion", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The file was written by a newer version (%3).") },
			{ "file.invalid", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The project file is not valid at %1.") },
			{ "file.unsupported", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The project file uses content this version does not support at %1.") },
			{ "file.readFailed", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Could not read %1: %2") },
			{ "file.writeFailed", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Could not write %1: %2") },
			{ "file.backupFailed", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Could not create the backup %1; nothing was saved.") },
			{ "file.printFailed", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Could not print on %1.") },
			{ "file.olderFormatOverwrite",
			  QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "%1 has the older file format %2; saving over it needs a confirmation, or save as a new file.") },
			{ "edit.unknownElement", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The element %1 does not exist.") },
			{ "edit.unknownDefinition", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The definition %1 is missing.") },
			{ "edit.noElements", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Nothing is selected.") },
			{ "edit.notBound", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The selection has no bound contact.") },
			{ "edit.notBindable", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Select one coil or contact to bind.") },
			{ "edit.noLinkedContacts", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Select one pushbutton or switch with linked contacts.") },
			{ "edit.notLinkable", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Select one pushbutton or switch to link contacts to.") },
			{ "edit.noContactVariant", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "%1 is not available with %2 contacts.") },
			{ "edit.noSettingRange", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "%1 is not available with a setting range up to %2 A.") },	// I-040
			{ "edit.contactWired", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Contact %1:%2 is wired; remove its wires before removing the contact.") },
			{ "edit.noContactList", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "%1 has no contacts to add or remove; only pushbuttons, switches and position switches do.") },	// T-221
			{ "edit.contactCount", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "%1 can have 1 to %2 contacts.") },
			{ "edit.lastContact", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "%1 keeps at least one contact.") },
			{ "edit.noInputCount", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "%1 has no inputs to add or remove; only AND, OR, NAND and NOR gates do.") },	// T-234
			{ "edit.inputCount", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "%1 can have %2 to %3 inputs.") },
			{ "edit.inputWired", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Input %1:%2 is wired; remove its wires before removing the input.") },
			{ "edit.terminalCollision",
			  QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The terminal designation %1 is already used by another terminal of %2.") },
			{ "edit.badParameterValue", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "This value does not fit the parameter %1.") },
			{ "edit.badColour", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "%2 is no colour for %1; enter it as #rrggbb.") },
			{ "edit.notTerminal", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "%1 is no terminal of a terminal strip.") },
			{ "edit.badStrip", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Enter the tag of a terminal strip, for example X1.") },
			{ "edit.stripTaken", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "%1 is a device that is not a terminal strip.") },
			// M3 (T-086). The formula errors, a bus mismatch with a single conductor, edit.deviceSplit, edit.busTypeInUse
			// and edit.definitionInUse are in messageText().
			{ "compile.unknownVariable", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Parameter %2: the formula %4 reads %3, which the enclosing block does not have.") },
			{ "compile.notInteger", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Parameter %2 must be a whole number, not %3.") },
			{ "compile.busMismatch", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Bus mismatch: %1 carries the bus type %2, %3 carries %4.") },
			{ "compile.mixedDomains", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Mixed domains on one net: %1 (%2) and %3 (%4).") },
			// Logic domain (T-196).
			{ "compile.logicTypeMismatch", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Different signal types on one logic net: %1 (%2) and %3 (%4).") },
			{ "erc.logicMultipleDrivers", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "A logic net is driven by more than one output: %1 and %2.") },
			{ "erc.logicUndriven", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Logic input %1: no output drives its net.") },
			// Logic engine (T-197).
			{ "runtime.logicConflict", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Logic conflict: the outputs drive %1 and %2; the net is undefined (X).") },
			{ "runtime.logicOscillation", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Logic oscillation: the nets still change after %1 delta cycles; the last values are kept.") },
			// Bridges (T-200).
			{ "runtime.outputOverload", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Digital output overload: %1 A at a rated current of %2 A. The output has switched off; it switches on again after its logic input has returned to 0.") },
			// IEC blocks (T-199).
			{ "runtime.logicDivisionByZero", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Division by zero: %1 / 0. The output of the DIV block is undefined (X) while the divisor is 0.") },
			{ "compile.unknownBusType",QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The bus type %2 of %1 does not exist.") },
			{ "compile.mixedFrequencies", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "AC sources with different frequencies: %1 Hz and %2 Hz. All AC sources must have the same frequency.") },	// T-175
			// I-040: messageText() picks the text by the bounds; this is the one with both.
			{ "erc.parameterOutOfRange", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "%1: the parameter %2 is %3, outside its range %4 to %5.") },
			{ "erc.orphanedParameterValue", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "%1 keeps a value for the parameter %2, which its definition no longer declares.") },
			// Full ERC (T-108). tooManyContacts: %2 is the contact kind as in the article (no, nc, main).
			{ "erc.terminalCollision", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Device %1 shows the terminal %2 on more than one pin.") },
			{ "erc.tooManyContacts", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Device %1 has %3 contacts of kind %2, but its article offers only %4.") },
			{ "erc.coilWithoutContacts", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The coil of %1 switches no contacts.") },
			{ "erc.unusedDevice", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Device %1 is not used by any part.") },
			{ "erc.unconnectedLabel", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Label %1 is not connected.") },
			{ "erc.singleNetLabel", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Net label %1 is the only one with this name.") },
			{ "erc.unpairedPageReference", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Page reference %1 has no partner with the same name.") },
			{ "erc.namedNetsJoined", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The nets %1 and %2 are connected.") },
			{ "erc.outsideFrame", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Lies outside the frame of sheet %1 (at %2, %3).") },
			{ "erc.signalSourceWithSupply",	// T-219
			  QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Signal source %1 shares a net with a supply: two sources feed the same net.") },
			{ "erc.signalSourcesConflict",
			  QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Signal sources of different potentials (%1 and %2) are connected.") },
			{ "edit.badFormula", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The formula %2 for %1 has a syntax error at position %3.") },
			{ "edit.badParameterKey", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "%1 is not a valid parameter key: start with a letter, then letters, digits or _.") },
			{ "edit.duplicateParameterKey", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The parameter key %1 is used twice.") },
			{ "edit.unknownParameterType", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Parameter %1: unknown type \"%2\".") },
			{ "edit.badParameterRange", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Parameter %1: the minimum %2 is above the maximum %3.") },
			{ "edit.multipleSheets", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The content spans more than one sheet; this works on one sheet only.") },
			{ "edit.portSelected", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The selection contains a port; a port cannot go into a new block.") },
			{ "edit.noPortDefinition", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "No port part is available, neither in the project nor in a library.") },
			{ "edit.noFreePlacement", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "No free place was found for the new parts.") },
			{ "edit.labelKindClash", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Potential %1 would join the net label or page reference %1 in %3; the block was not dissolved.") },	// I-023
			{ "edit.unknownBusType", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The bus type %1 does not exist.") },
			{ "edit.busTypeNameTaken", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The bus type name %1 is already taken.") },
			{ "edit.readOnlyDefinition", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "%2 comes from the library %3 and is read-only; make a local copy to change it.") },
			{ "edit.notLibraryDefinition", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "This definition does not come from a library.") },
			{ "edit.notBlock", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "%1 is not a block.") },
			{ "edit.rootDefinition", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "This is not possible with the root block.") },
			{ "edit.locked", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The block %2 is locked; unlock it to open it.") },
			{ "edit.badAppearance", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The appearance is not valid (%1).") },
			{ "edit.badRotation", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The rotation %1 is not allowed: use 0, 90, 180 or 270.") },
			{ "edit.emptyClipboard", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The clipboard holds nothing to paste.") },
			{ "edit.lastSheet", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The last sheet of a block cannot be deleted.") },
			{ "edit.logicTypeMismatch", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "This would join logic signals of different types on one net: %1 (%2) and %3 (%4).") },	// T-233
			{ "edit.notEditable", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "%1 cannot be changed on the instance.") },
			{ "edit.notMovable", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The element %1 cannot be moved.") },
			{ "edit.outsideFrame", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Nothing can be placed outside the frame of sheet %1 (at %2, %3).") },
			{ "edit.pinPositionTaken", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Another pin is already at %1 %2.") },
			{ "edit.recursiveDefinition", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "A block may not contain itself.") },
			{ "edit.refused", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "%1 was refused.") },
			{ "edit.resourceIdTaken", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The resource name %1 is already taken.") },
			{ "edit.unknownKey", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "%1 is not a parameter or action of this part.") },
			{ "edit.unknownResource", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The image %1 does not exist.") },
			{ "edit.badSymbol", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The symbol is not valid at %1.") },
			{ "edit.badPinCount", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "A part with the behaviour %1 cannot have %2 pins (allowed: %3).") },
			{ "edit.behaviourParameter", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The behaviour %2 has no parameter %1 of this kind.") },
			{ "edit.behaviourAction", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The behaviour %2 has no action %1, or it is listed twice.") },
			{ "edit.actionType", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The behaviour %2 does not read the action %1 as %3; its type cannot change.") },	// T-192
			{ "edit.notAnalogAction",
			  QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "%1 is not an analog action: range, step, unit, a down key and a start value belong to analog actions only.") },
			{ "edit.badAnalogRange", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The range of %1 is empty: the minimum %2 must be below the maximum %3.") },
			{ "edit.badAnalogStep", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The step %2 of %1 must be above 0 and at most the width of the range, %3.") },
			{ "edit.analogOutOfRange", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The start value %2 of %1 is outside its range %3 to %4.") },	// T-193
			{ "edit.badKeyPair",QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The up and down keys of %1 are both %2; choose two different keys.") },
			{ "edit.unknownBehaviour", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "There is no behaviour %1 a part can be built on.") },
			{ "edit.notPart", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "%1 is not a part.") },
			{ "edit.badDrives", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "%1 is neither a signal of the behaviour nor an action of the part, so it cannot drive the device.") },
			{ "edit.unsupportedSheet", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The sheet %1 is of the unknown kind \"%2\" and cannot be edited.") },
			{ "edit.wireNotOrthogonal", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The wire segment from (%1, %2) to (%3, %4) is neither horizontal nor vertical.") },
			{ "edit.wireTooShort", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "A wire needs at least two points.") },
			{ "edit.badWireVertex", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Wire %1 has no point %2.") },
			{ "edit.badLabelName", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "A label needs a name.") },	// T-099
			{ "edit.badShape", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The graphic is not valid (at \"%1\").") },
			{ "edit.unsupportedLabel", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The label %1 is of the unknown kind \"%2\" and cannot be edited.") },
			{ "edit.unusualTag", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The device tag %1 does not follow IEC 81346-2 (one to three class letters and a number, e.g. Q1).") },	// T-102
			{ "edit.duplicateTag", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The device tag %1 would be used twice in one block; nothing was replaced.") },	// T-102
			{ "file.noPath", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The project has no file name yet; use Save As.") },
			{ "file.notImage", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "%1 is not an image.") },
			{ "file.tooLarge", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "%1 is too large (the limit is %2).") },
			{ "library.foreignDefinition", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The definition comes from the library %2; it can only be exported from there.") },
			{ "library.launchFailed", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The library %1 could not be opened in a new window.") },	// T-083
			{ "library.projectFile", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "%1 is the open project; choose another file as the library.") },
			{ "library.unreadable", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The library %1 could not be read: %2") },	// T-097
			{ "library.upToDate", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "%2 is up to date: its library offers no newer revision.") },	// T-084
			{ "scope.unsupportedSignal", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The Scope cannot show %1: it shows logic and boolean signals only; analog signals (potentials, currents, measured values) cannot be shown yet.") },	// T-231
			{ "query.noValue", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "%1 has no value.") },
			{ "sim.notAnAction", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "%1 is not an action.") },
			{ "sim.notTunable", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The parameter %1 is not tunable: it cannot change while the simulation runs.") },	// T-180
			{ "sim.notThreaded", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "%1 needs a threaded simulation.") },
			{ "sim.running", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "%1 is not possible while the simulation runs.") },
			{ "sim.timeout", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "%1 timed out.") },
			{ "sim.unknownSnapshot", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "There is no snapshot named \"%1\".") },	// T-183
			{ "sim.traceTruncated", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The signal recording reached its limit of %1 points; from now on its oldest points are dropped.") },	// T-172
			{ "sim.unnamedTarget", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The action %1 has no name a recording can use.") },
			{ "sim.replayAfterStart", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "A replay starts at time 0, but the simulation is at %1 s; restart it to replay.") },	// T-204
			{ "sim.badStimulusFile", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "%1 is not a valid stimulus file (%2).") },	// T-204
			{ "test.passed", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Test passed: %1.") },	// T-204
			{ "test.failed", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "Test failed: %1 (%2).") },	// T-203
			{ "test.scriptError", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The test %1 stopped with an error: %2") },	// T-203
			{ "test.unknownTest", QT_TRANSLATE_NOOP("CircuitSimulator::MessagesPanel", "The project has no test named \"%1\".") },	// T-203
		};

		// Fills %1, %2, ... from `arguments`; placeholders without an argument stay as they are.
		QString filled(QString text, const QStringList& arguments)
		{
			for (qsizetype i = arguments.size(); i > 0; --i)	// %10 before %1
				text.replace(QLatin1Char('%') + QString::number(i), arguments[i - 1]);
			return text;
		}

		QString deviceText(const Definition& block, Id device)
		{
			const Device* found = block.device(device);
			return found && !found->tag.isEmpty() ? found->tag : QStringLiteral("#%1").arg(device);
		}

		// The path, below the compiled root, of the block instance that holds the location's element: a runtime
		// location carries it, a compile or ERC location the element's own path (Diagnostic::Location).
		InstancePath blockPathOf(const Diagnostic& diagnostic, const Diagnostic::Location& location)
		{
			if (diagnostic.source == Diagnostic::Source::Runtime || location.instancePath.empty())
				return location.instancePath;
			return InstancePath(location.instancePath.begin(), location.instancePath.end() - 1);
		}

		// The short form of `path` below the block `from`: the instances' tags (else "#<id>") joined by "/" ("A1/A3").
		QString pathText(const Project& project, const QUuid& from, const InstancePath& path)
		{
			QStringList steps;
			const Definition* block = project.definition(from);
			for (const Id id : path)
			{
				const Instance* instance = block ? block->instance(id) : nullptr;
				steps.append(instance && instance->device() != 0 ? deviceText(*block, instance->device()) : QStringLiteral("#%1").arg(id));
				block = instance ? project.definitionOf(*instance) : nullptr;
			}
			return steps.join(QLatin1Char('/'));
		}
	}

	MessagesPanel::MessagesPanel(ProjectSession& session, QWidget* parent)
		: QWidget(parent)
		, m_session(session)
	{
		setObjectName("messages");

		QHBoxLayout* bar = new QHBoxLayout();
		bar->setContentsMargins(0, 0, 0, 0);
		const std::pair<Category, QString> filters[] = { { Category::Compile, tr("Compile") }, { Category::Erc, tr("ERC") },
														 { Category::Runtime, tr("Runtime") }, { Category::Command, tr("Command") } };
		const char* const names[] = { "compile", "erc", "runtime", "command" };
		for (const auto& [category, title] : filters)
		{
			QToolButton* button = new QToolButton(this);
			button->setObjectName(QStringLiteral("messages.filter.") + QString::fromLatin1(names[int(category)]));
			button->setText(title);
			button->setToolTip(tr("Show or hide the %1 messages").arg(title));
			button->setCheckable(true);
			button->setChecked(true);
			button->setAutoRaise(true);
			connect(button, &QToolButton::toggled, this, [this]() { applyFilter(); });
			bar->addWidget(button);
			m_filters.emplace(category, button);
		}
		bar->addStretch();
		QToolButton* clearButton = new QToolButton(this);
		clearButton->setObjectName("messages.clear");
		clearButton->setText(tr("Clear"));
		clearButton->setToolTip(tr("Remove all messages"));
		clearButton->setAutoRaise(true);
		connect(clearButton, &QToolButton::clicked, this, [this]() { clear(); });
		bar->addWidget(clearButton);

		m_table = new QTableWidget(0, ColumnCount, this);
		m_table->setObjectName("messages.table");
		m_table->setHorizontalHeaderLabels({ tr("Severity"), tr("Message"), tr("Location"), tr("Source") });
		m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
		m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
		m_table->setSelectionMode(QAbstractItemView::ExtendedSelection);	// copyable rows (T-228)
		m_table->setWordWrap(false);
		m_table->verticalHeader()->hide();
		m_table->horizontalHeader()->setSectionResizeMode(SeverityColumn, QHeaderView::ResizeToContents);
		m_table->horizontalHeader()->setSectionResizeMode(MessageColumn, QHeaderView::Stretch);
		m_table->horizontalHeader()->setSectionResizeMode(LocationColumn, QHeaderView::ResizeToContents);
		m_table->horizontalHeader()->setSectionResizeMode(SourceColumn, QHeaderView::ResizeToContents);
		connect(m_table, &QTableWidget::activated, this, [this](const QModelIndex& index) { activate(index.row()); });
		connect(m_table, &QTableWidget::cellClicked, this, [this](int row, int) { attend(row); });

		// Copy and Copy all (T-228). The shortcut is shown in the menu; the key itself is taken by the event filter, so
		// that the window's edit.copy does not get it while the table has the focus.
		m_copy = new QAction(tr("Copy"), m_table);
		m_copy->setObjectName(QStringLiteral("messages.copy"));
		m_copy->setShortcut(QKeySequence::Copy);
		m_copy->setShortcutContext(Qt::WidgetShortcut);
		connect(m_copy, &QAction::triggered, this, [this]() { copyRows(false); });
		m_copyAll = new QAction(tr("Copy all"), m_table);
		m_copyAll->setObjectName(QStringLiteral("messages.copyAll"));
		connect(m_copyAll, &QAction::triggered, this, [this]() { copyRows(true); });
		m_table->addAction(m_copy);
		m_table->addAction(m_copyAll);
		m_table->setContextMenuPolicy(Qt::ActionsContextMenu);
		m_table->installEventFilter(this);

		QVBoxLayout* layout = new QVBoxLayout(this);
		layout->setContentsMargins(2, 2, 2, 2);
		layout->setSpacing(2);
		layout->addLayout(bar);
		layout->addWidget(m_table);

		connect(&m_session, &ProjectSession::modeChanged, this, [this](bool simulating) {
			if (!simulating)
				return;
			// A new run: its compile findings (ERC warnings do not block, D1) and a fresh runtime log.
			m_check.clear();
			for (const Diagnostic& diagnostic : m_session.context().findings)
				m_check.push_back({ diagnostic, {}, m_session.context().simulationRoot });
			m_runtime.clear();
			m_logRead = 0;
			m_replay.reset();	// a replay that started the run is read again from its first result
			m_replayRead = 0;
			rebuild();
		});
		connect(&m_session, &ProjectSession::framePublished, this, [this](const std::shared_ptr<const Frame>& frame) { readFrame(frame); });
		connect(&m_session, &ProjectSession::commandFinished, this, [this](const QString& id, bool ok) {
			// A replaced document (file.open, file.new, file.close) makes every row stale.
			if (ok && (id == QLatin1String("file.open") || id == QLatin1String("file.new") || id == QLatin1String("file.close")))
				clear();
			// A command that ran the simulation (sim.advance, sim.step) need not wait for the queued frame.
			else if (const SimulationRunner* runner = m_session.context().runner.get())
				readFrame(runner->frame());
		});
	}

	MessagesPanel::~MessagesPanel() = default;

	void MessagesPanel::setView(SheetView* view)
	{
		m_view = view;
	}

	void MessagesPanel::setCheckResults(const std::vector<Diagnostic>& diagnostics, const QUuid& root)
	{
		m_check.clear();
		for (const Diagnostic& diagnostic : diagnostics)
			m_check.push_back({ diagnostic, {}, root });
		rebuild();
	}

	void MessagesPanel::addFailure(const QString& command, const CommandResult& result)
	{
		std::vector<Row> check;
		for (const Diagnostic& diagnostic : result.diagnostics)
		{
			const Category category = categoryOf(diagnostic.source);
			if (category == Category::Compile || category == Category::Erc)
				check.push_back({ diagnostic, command, {} });	// the GUI's sim.start compiles the project's root
			else
				m_command.push_back({ diagnostic, command, {} });
		}
		if (result.diagnostics.empty())
		{
			Diagnostic failed;
			failed.source = Diagnostic::Source::Command;
			failed.code = QStringLiteral("command.failed");
			failed.arguments = QStringList{ command };
			m_command.push_back({ failed, command, {} });
		}
		if (!check.empty())
			m_check = std::move(check);
		if (m_command.size() > std::size_t(kMaxCommandRows))
			m_command.erase(m_command.begin(), m_command.end() - kMaxCommandRows);
		rebuild();
	}

	void MessagesPanel::clear()
	{
		m_check.clear();
		m_runtime.clear();
		m_command.clear();
		// The runtime log already read stays read: clearing hides it until new entries come.
		if (const SimulationRunner* runner = m_session.context().runner.get())
			if (const std::shared_ptr<const Frame> frame = runner->frame())
				m_logRead = std::max(m_logRead, frame->log.size());
		if (const std::shared_ptr<ReplayState>& replay = m_session.context().replay)
		{
			m_replay = replay;
			m_replayRead = replay->results.size();
		}
		rebuild();
	}

	int MessagesPanel::rowCount() const
	{
		return m_table->rowCount();
	}

	int MessagesPanel::count(Diagnostic::Severity severity) const
	{
		int n = 0;
		for (const Row* row : m_shown)
			if (row->diagnostic.severity == severity)
				++n;
		return n;
	}

	void MessagesPanel::setCategoryShown(Category category, bool shown)
	{
		m_filters.at(category)->setChecked(shown);
	}

	bool MessagesPanel::categoryShown(Category category) const
	{
		return m_filters.at(category)->isChecked();
	}

	int MessagesPanel::shownRowCount() const
	{
		int n = 0;
		for (int row = 0; row < m_table->rowCount(); ++row)
			if (!m_table->isRowHidden(row))
				++n;
		return n;
	}

	bool MessagesPanel::activate(int row)
	{
		if (row < 0 || std::size_t(row) >= m_shown.size())
			return false;
		return go(*m_shown[std::size_t(row)]);
	}

	bool MessagesPanel::jumpTo(const Diagnostic& diagnostic, const QUuid& root)
	{
		return go(Row{ diagnostic, {}, root });
	}

	bool MessagesPanel::go(const Row& row)
	{
		const std::optional<Jump> jump = jumpOf(row);
		if (!jump)
			return false;
		SheetView* view = m_view;
		if (!shows(view, *jump))
		{
			if (!m_locator)
				return false;
			view = m_locator(jump->block, jump->sheet, jump->exact ? jump->path : InstancePath());	// becomes current
			if (!shows(view, *jump))
				return false;
		}
		m_session.setSelection({ jump->element });
		view->bringIntoView(jump->elements);
		view->attend(jump->element);
		view->setFocus();
		return true;
	}

	bool MessagesPanel::attend(int row)
	{
		if (row < 0 || std::size_t(row) >= m_shown.size() || !m_view)
			return false;
		const std::optional<Jump> jump = jumpOf(*m_shown[std::size_t(row)]);
		if (!jump || !shows(m_view, *jump))
			return false;
		m_view->bringIntoView(jump->elements);	// T-135
		return m_view->attend(jump->element);
	}

	QString MessagesPanel::rowsText(bool all) const
	{
		std::vector<int> rows;
		if (all)
			for (int row = 0; row < m_table->rowCount(); ++row)
				rows.push_back(row);
		else
		{
			for (const QModelIndex& index : m_table->selectionModel()->selectedRows())
				rows.push_back(index.row());
			std::sort(rows.begin(), rows.end());
		}
		QStringList lines;
		for (const int row : rows)
		{
			if (m_table->isRowHidden(row))
				continue;
			QStringList cells;
			for (int column = 0; column < ColumnCount; ++column)
			{
				const QTableWidgetItem* item = m_table->item(row, column);
				cells.append(item ? item->text() : QString());
			}
			lines.append(cells.join(QLatin1Char('\t')));
		}
		return lines.join(QLatin1Char('\n'));
	}

	bool MessagesPanel::copyRows(bool all)
	{
		const QString text = rowsText(all);
		if (text.isEmpty())
			return false;
		QApplication::clipboard()->setText(text);
		return true;
	}

	bool MessagesPanel::eventFilter(QObject* watched, QEvent* event)
	{
		if (watched == m_table && (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress)
			&& static_cast<QKeyEvent*>(event)->matches(QKeySequence::Copy))
		{
			event->accept();
			if (event->type() == QEvent::KeyPress)
				copyRows(false);
			return true;
		}
		return QWidget::eventFilter(watched, event);
	}

	MessagesPanel::Category MessagesPanel::categoryOf(Diagnostic::Source source)
	{
		switch (source)
		{
		case Diagnostic::Source::Erc:
			return Category::Erc;
		case Diagnostic::Source::Compile:
			return Category::Compile;
		case Diagnostic::Source::Runtime:
			return Category::Runtime;
		case Diagnostic::Source::Test:
		case Diagnostic::Source::File:
		case Diagnostic::Source::Edit:
		case Diagnostic::Source::Command:
			break;
		}
		return Category::Command;
	}

	QString MessagesPanel::messageText(const Diagnostic& diagnostic, bool withTime)
	{
		QString text;
		if (diagnostic.code == QLatin1String("command.failed"))
			text = filled(tr("%1 failed."), diagnostic.arguments);
		// A collision with a terminal of a part without a device names no device.
		else if (diagnostic.code == QLatin1String("edit.terminalCollision") && diagnostic.arguments.size() >= 2 && diagnostic.arguments[1].isEmpty())
			text = filled(tr("The terminal designation %1 is already used."), diagnostic.arguments);
		// A dangling wire whose net reaches no pin has no net name.
		else if (diagnostic.code == QLatin1String("erc.danglingWireEnd") && (diagnostic.arguments.size() < 3 || diagnostic.arguments[2].isEmpty()))
			text = tr("A wire end is not connected; its wire reaches no part.");
		// The number of live windings picks the plural form.
		else if (diagnostic.code == QLatin1String("runtime.phaseMissing"))
			text = tr("Phase loss: only %n winding(s) are live.", nullptr, diagnostic.arguments.value(0).toInt());
		// cause, amperes, setting: the cause (thermal or magnetic release, T-165; residual current or a blown fuse, T-171)
		// picks the text. A residual current comes in milliamperes.
		else if (diagnostic.code == QLatin1String("runtime.protectionTripped"))
		{
			const QString cause = diagnostic.arguments.value(0);
			if (cause == QLatin1String("magnetic"))
				text = filled(tr("Tripped by the magnetic release: %2 A at a setting of %3 A."), diagnostic.arguments);
			else if (cause == QLatin1String("residual"))
				text = filled(tr("Tripped by the residual current: %2 mA at a rated residual current of %3 mA."), diagnostic.arguments);
			else if (cause == QLatin1String("blown"))
				text = filled(tr("Fuse blown: %2 A at a rated current of %3 A."), diagnostic.arguments);
			else
				text = filled(tr("Tripped by the thermal release (overload): %2 A at a setting of %3 A."), diagnostic.arguments);
		}
		// where, key, entry, position, reason, token: the reason picks the text (T-072).
		else if (diagnostic.code == QLatin1String("compile.formulaError"))
		{
			const QString reason = diagnostic.arguments.value(4);
			if (reason == QLatin1String("divisionByZero"))
				text = filled(tr("Parameter %2: the formula %3 divides by zero."), diagnostic.arguments);
			else if (reason == QLatin1String("notFinite"))
				text = filled(tr("Parameter %2: the formula %3 gives no finite number."), diagnostic.arguments);
			else
				text = filled(tr("Parameter %2: the formula %3 has a syntax error at position %4."), diagnostic.arguments);
		}
		// A bus net with a single-conductor pin names no second bus type.
		else if (diagnostic.code == QLatin1String("compile.busMismatch") && diagnostic.arguments.value(3).isEmpty())
			text = filled(tr("Bus mismatch: %1 carries the bus type %2, but %3 is a single conductor."), diagnostic.arguments);
		// One argument per device tag.
		else if (diagnostic.code == QLatin1String("edit.deviceSplit"))
			text = tr("Device %1 has parts outside the selection; a device moves with all its parts.").arg(diagnostic.arguments.join(QStringLiteral(", ")));
		// The number of uses picks the plural form.
		else if (diagnostic.code == QLatin1String("edit.busTypeInUse"))
			text = tr("The bus type is still used in %n place(s).", nullptr, diagnostic.arguments.value(1).toInt());
		// The allowed pin counts come in English (diagnostic arguments are language-neutral) and are shown in the UI
		// language (I-024).
		else if (diagnostic.code == QLatin1String("edit.badPinCount") && diagnostic.arguments.size() >= 3)
		{
			QStringList arguments = diagnostic.arguments;
			if (const std::optional<PinRule> rule = PinRule::fromText(arguments[2]))
				arguments[2] = rule->text();
			text = filled(tr("A part with the behaviour %1 cannot have %2 pins (allowed: %3)."), arguments);
		}
		// instance, key, value, min, max (I-040): a missing bound picks the text with the other one.
		else if (diagnostic.code == QLatin1String("erc.parameterOutOfRange"))
		{
			if (diagnostic.arguments.value(3).isEmpty())
				text = filled(tr("%1: the parameter %2 is %3, above its maximum %5."), diagnostic.arguments);
			else if (diagnostic.arguments.value(4).isEmpty())
				text = filled(tr("%1: the parameter %2 is %3, below its minimum %4."), diagnostic.arguments);
			else
				text = filled(tr("%1: the parameter %2 is %3, outside its range %4 to %5."), diagnostic.arguments);
		}
		else if (diagnostic.code == QLatin1String("edit.definitionInUse"))
			text = tr("The definition is still placed %n time(s).", nullptr, diagnostic.arguments.value(1).toInt());
		else
			for (const MessageEntry& entry : kMessages)
				if (diagnostic.code == QLatin1String(entry.code))
				{
					text = filled(tr(entry.text), diagnostic.arguments);
					break;
				}
		if (text.isEmpty())
			text = diagnostic.arguments.isEmpty() ? diagnostic.code
												  : diagnostic.code + QStringLiteral(" (") + diagnostic.arguments.join(QStringLiteral(", ")) + QLatin1Char(')');
		if (withTime && diagnostic.source == Diagnostic::Source::Runtime)
			text += QLatin1Char(' ') + tr("(t = %1 s)").arg(diagnostic.time, 0, 'f', 3);
		return text;
	}

	void MessagesPanel::readFrame(const std::shared_ptr<const Frame>& frame)
	{
		bool changed = false;
		if (frame && frame->log.size() > m_logRead)
		{
			for (std::size_t i = m_logRead; i < frame->log.size(); ++i)
			{
				const LogEntry& entry = frame->log[i];
				if (entry.kind != LogEntry::Kind::Cleared)
					m_runtime.push_back({ entry.diagnostic, {}, m_session.context().simulationRoot });
			}
			m_logRead = frame->log.size();
			changed = true;
		}
		// T-204: the replay's checked expectations, pass and fail, as they come.
		const std::shared_ptr<ReplayState>& replay = m_session.context().replay;
		if (replay && m_replay.lock() != replay)
		{
			m_replay = replay;
			m_replayRead = 0;
		}
		if (replay && replay->results.size() > m_replayRead)
		{
			for (std::size_t i = m_replayRead; i < replay->results.size(); ++i)
				m_runtime.push_back({ replayDiagnostic(replay->results[i]), {}, m_session.context().simulationRoot });
			m_replayRead = replay->results.size();
			changed = true;
		}
		if (!changed)
			return;
		if (m_runtime.size() > std::size_t(kMaxRuntimeRows))
			m_runtime.erase(m_runtime.begin(), m_runtime.end() - kMaxRuntimeRows);
		rebuild();
	}

	void MessagesPanel::rebuild()
	{
		m_shown.clear();
		for (const std::vector<Row>* group : { &m_check, &m_runtime, &m_command })
			for (const Row& row : *group)
				m_shown.push_back(&row);

		QStyle* style = QApplication::style();
		const QIcon errorIcon = style->standardIcon(QStyle::SP_MessageBoxCritical);
		const QIcon warningIcon = style->standardIcon(QStyle::SP_MessageBoxWarning);
		const QIcon infoIcon = style->standardIcon(QStyle::SP_MessageBoxInformation);
		const QString sources[] = { tr("Compile"), tr("ERC"), tr("Runtime"), tr("Command") };

		m_table->setUpdatesEnabled(false);
		m_table->clearContents();
		m_table->setRowCount(int(m_shown.size()));
		for (std::size_t i = 0; i < m_shown.size(); ++i)
		{
			const Row& shown = *m_shown[i];
			const Diagnostic& diagnostic = shown.diagnostic;
			const int row = int(i);
			QTableWidgetItem* severity = nullptr;
			switch (diagnostic.severity)
			{
			case Diagnostic::Severity::Error:
				severity = new QTableWidgetItem(errorIcon, tr("Error"));
				break;
			case Diagnostic::Severity::Warning:
				severity = new QTableWidgetItem(warningIcon, tr("Warning"));
				break;
			case Diagnostic::Severity::Info:
				severity = new QTableWidgetItem(infoIcon, tr("Info"));
				break;
			}
			severity->setData(Qt::UserRole, diagnostic.code);
			const std::optional<Jump> jump = jumpOf(shown);
			severity->setData(kElementRole, qulonglong(jump ? jump->element : 0));
			m_table->setItem(row, SeverityColumn, severity);
			const QString text = messageText(diagnostic);
			QTableWidgetItem* message = new QTableWidgetItem(text);
			message->setToolTip(text + QLatin1Char('\n') + diagnosticLine(diagnostic));	// the whole text, also when the column cuts it (T-228)
			m_table->setItem(row, MessageColumn, message);
			m_table->setItem(row, LocationColumn, new QTableWidgetItem(locationText(m_session.context().project, diagnostic, shown.root)));
			m_table->setItem(row, SourceColumn, new QTableWidgetItem(sources[int(categoryOf(diagnostic.source))]));
		}
		applyFilter();
		m_table->setUpdatesEnabled(true);

		emit countsChanged(count(Diagnostic::Severity::Warning), count(Diagnostic::Severity::Error));
	}

	void MessagesPanel::applyFilter()
	{
		for (std::size_t i = 0; i < m_shown.size(); ++i)
			m_table->setRowHidden(int(i), !categoryShown(categoryOf(m_shown[i]->diagnostic.source)));
	}

	std::optional<MessagesPanel::Jump> MessagesPanel::jumpOf(const Row& row) const
	{
		const CommandContext& context = m_session.context();
		const Project& project = context.project;
		const Diagnostic& diagnostic = row.diagnostic;
		const QUuid root = row.root.isNull() ? project.root : row.root;
		const QUuid shownBlock = m_view ? m_view->block() : context.block;
		const Id shownSheet = m_view ? m_view->sheet() : context.sheet;
		const InstancePath shownPath = m_view ? m_view->instancePath() : context.instancePath;
		std::optional<Jump> best;
		InstancePath bestInner;
		for (const Diagnostic::Location& location : diagnostic.locations)
		{
			const Definition* block = project.definition(location.definition);
			if (!block || block->kind() != Definition::Kind::Block || location.element == 0)
				continue;	// a part's pins are named by the message
			// The deepest location wins (a short circuit's nested wire over its source at the root), ties the first.
			const InstancePath inner = blockPathOf(diagnostic, location);
			if (best && inner.size() <= best->depth)
				continue;
			// The sheet that holds the element, the shown one first; a device jumps to its first instance there.
			std::vector<const Sheet*> sheets;
			if (block->id() == shownBlock)
				if (const Sheet* shown = block->sheet(shownSheet))
					sheets.push_back(shown);
			for (const Sheet& sheet : block->sheets())
				if (std::find(sheets.begin(), sheets.end(), &sheet) == sheets.end())
					sheets.push_back(&sheet);
			for (const Sheet* sheet : sheets)
			{
				const auto& instances = sheet->instances();
				const auto& wires = sheet->wires();
				Id element = 0;
				if (std::any_of(instances.begin(), instances.end(), [&location](const Instance& instance) { return instance.id() == location.element; })
					|| std::any_of(wires.begin(), wires.end(), [&location](const Wire& wire) { return wire.id() == location.element; }))
					element = location.element;
				else if (block->device(location.element))
				{
					const auto first = std::find_if(instances.begin(), instances.end(), [&location](const Instance& instance) { return instance.device() == location.element; });
					element = first == instances.end() ? 0 : first->id();
				}
				if (element == 0)
					continue;
				Jump jump{ block->id(), sheet->id(), element, {}, false, inner.size() };
				if (!inner.empty())
				{
					// The path counts from the compiled root; below a block compiled standalone, the instance of it
					// the view shows leads there, else its first one (none: the block is not placed, any instance).
					std::optional<InstancePath> prefix;
					if (root == project.root)
						prefix = InstancePath();
					else if (root == shownBlock)
						prefix = shownPath;
					else if (const std::vector<InstancePath> prefixes = instancePathsOf(project, root); !prefixes.empty())
						prefix = prefixes.front();
					if (prefix)
					{
						jump.path = *prefix;
						jump.path.insert(jump.path.end(), inner.begin(), inner.end());
						jump.exact = true;
					}
				}
				if (!jump.exact && block->id() == shownBlock)
					jump.path = shownPath;
				best = jump;
				bestInner = inner;
				break;
			}
		}
		if (best)
		{
			// The area to bring into view (T-135): the element and the message's other elements of that block at the
			// same path (bringIntoView skips those not on the jump's sheet).
			best->elements.push_back(best->element);
			for (const Diagnostic::Location& location : diagnostic.locations)
				if (location.definition == best->block && location.element != 0 && location.element != best->element
					&& blockPathOf(diagnostic, location) == bestInner)
					best->elements.push_back(location.element);
		}
		return best;
	}

	bool MessagesPanel::shows(const SheetView* view, const Jump& jump)
	{
		return view && view->block() == jump.block && view->sheet() == jump.sheet && (!jump.exact || view->instancePath() == jump.path);
	}

	QString MessagesPanel::locationText(const Project& project, const Diagnostic& diagnostic, const QUuid& root)
	{
		const QUuid from = root.isNull() ? project.root : root;
		QStringList parts;
		for (const Diagnostic::Location& location : diagnostic.locations)
		{
			const Definition* definition = project.definition(location.definition);
			// Locations in a part (its pins) are named by the message; a block element by its tag or id.
			if (!definition || definition->kind() == Definition::Kind::Part || location.element == 0)
				continue;
			QString text;
			if (const Instance* instance = definition->instance(location.element))
				text = instance->device() != 0 ? deviceText(*definition, instance->device()) : QStringLiteral("#%1").arg(location.element);
			else if (definition->wire(location.element))
				text = tr("wire #%1").arg(location.element);
			else if (definition->device(location.element))
				text = deviceText(*definition, location.element);
			else if (const Sheet* sheet = definition->sheet(location.element))
				text = sheet->name;
			else
				text = QStringLiteral("#%1").arg(location.element);
			// Below the root: the instance path from the compiled root ("A1/K2") and the definition's name (T-086).
			const InstancePath inner = blockPathOf(diagnostic, location);
			if (!inner.empty())
				text = pathText(project, from, inner) + QLatin1Char('/') + text;
			if (definition->id() != project.root)
				text = QStringLiteral("%1 (%2)").arg(text, localized(definition->name, uiLanguage()));
			if (!parts.contains(text))
				parts.append(text);
		}
		return parts.join(QStringLiteral(", "));
	}

	bool MessagesPanel::hasMessage(const QString& code)
	{
		static const char* const special[] = { "command.failed", "runtime.phaseMissing", "runtime.protectionTripped", "compile.formulaError", "edit.deviceSplit", "edit.busTypeInUse",
											   "edit.definitionInUse" };
		return std::any_of(std::begin(special), std::end(special), [&code](const char* known) { return code == QLatin1String(known); })
			|| std::any_of(std::begin(kMessages), std::end(kMessages), [&code](const MessageEntry& entry) { return code == QLatin1String(entry.code); });
	}
}
