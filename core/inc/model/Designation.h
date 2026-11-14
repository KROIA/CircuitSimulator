// @file Designation.h
// @brief Device designation (D-045 Q1, IEC 81346): the tag with its prefix sign and the function and location aspects.
#pragma once

#include "CircuitSimulator_base.h"
#include "model/Project.h"
#include <QString>
#include <QUuid>

namespace CircuitSimulator
{
	// The designation of `device` of block `block` as shown on sheet `sheet`, e.g. "=A1+S2-Q1" (T-095).
	//   - Aspects: a device's own function (`=`) and location (`+`), else the sheet's (its devices inherit them).
	//     settings.tags.aspects Auto shows each aspect of the device that is set and differs from the sheet's; Always
	//     shows the device's, else the sheet's; Never shows none.
	//   - Tag: with the prefix sign `-` when settings.tags.prefixSign is set or an aspect is shown, e.g. "-Q1", "Q1".
	// Sheet 0 (or a sheet the block lacks) has no aspects. Empty when the block or device does not exist; an empty tag
	// gives the aspects only.
	CIRCUIT_SIMULATOR_API QString deviceDesignation(const Project& project, const QUuid& block, Id sheet, Id device);

	// IEC 81346-2 tag scheme (D-045 Q1, T-102). A scheme tag is one to three class letters A-Z (without I and O, which
	// the standard does not use), then a number: "Q1", "KF12", "S0". Anything else (lower case, no number, a sign, a
	// suffix) is allowed but unusual (edit.unusualTag).
	CIRCUIT_SIMULATOR_API bool isSchemeTag(const QString& tag);
	// The letters a tag starts with ("Q" of "Q12", "kf" of "kf3"); empty when it starts with something else.
	CIRCUIT_SIMULATOR_API QString tagLetters(const QString& tag);
}
