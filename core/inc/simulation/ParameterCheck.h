// @file ParameterCheck.h
// @brief ERC check of instance parameter values against the declarations of their definitions (T-073; D-042, 04
// section 5: dangling references are kept and reported, never deleted).
#pragma once

#include "model/Diagnostic.h"
#include "model/Project.h"

namespace CircuitSimulator
{
	// The orphaned parameter values under the block definition `root`: an instance value whose key the instance's
	// definition (part or block) does not declare, e.g. after block.setParameters removed or renamed the key. Like
	// compile(), each block definition the walk reaches from `root` is checked once (blocks depth-first, instances in id
	// order, keys sorted); instances of a missing or unknown definition are skipped.
	//   erc.orphanedParameterValue  instance, key    warning (source Erc), at the instance
	// `instance` is the tag of the instance's device, else "#<id>". Runs next to compile() wherever ERC findings are
	// gathered (erc.run, query.diagnostics, sim.start).
	CIRCUIT_SIMULATOR_API std::vector<Diagnostic> orphanedParameterValues(const Project& project, const QUuid& root);
}
