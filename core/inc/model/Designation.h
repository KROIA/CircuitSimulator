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
}
