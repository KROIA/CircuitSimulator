// @file ParameterCheck.h
// @brief ERC check of instance parameter values against the declarations of their definitions (T-073; D-042, 04
// section 5: dangling references are kept and reported, never deleted; I-040: values outside the declared range).
#pragma once

#include "model/Diagnostic.h"
#include "model/Project.h"

namespace CircuitSimulator
{
	// The parameter values under the block definition `root` that do not fit their declarations. Like compile(), each
	// block definition the walk reaches from `root` is checked once (blocks depth-first, instances in id order, keys
	// sorted); instances of a missing or unknown definition are skipped.
	//   erc.orphanedParameterValue  instance, key                    warning (source Erc), at the instance: a value
	//                               whose key the instance's definition (part or block) does not declare, e.g. after
	//                               block.setParameters removed or renamed the key (T-073);
	//   erc.parameterOutOfRange     instance, key, value, min, max   warning (source Erc), at the instance: a literal
	//                               number below the declared minimum or above the declared maximum (I-040, e.g. Ir
	//                               21.5 A on a motor protection switch of 1.6-2.5 A); min or max is empty when the
	//                               declaration has none. A formula value is not checked here.
	// `instance` is the tag of the instance's device, else "#<id>"; numbers as QString::number writes them. Runs next
	// to compile() wherever ERC findings are gathered (erc.run, query.diagnostics, sim.start).
	CIRCUIT_SIMULATOR_API std::vector<Diagnostic> parameterValueFindings(const Project& project, const QUuid& root);
}
