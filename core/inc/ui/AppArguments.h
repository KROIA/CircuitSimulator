// @file AppArguments.h
// @brief AppArguments: the command line of the window app CircuitSim, `[--profile <file.prof>] [--run] [<project>]` (T-062).
#pragma once

#include "CircuitSimulator_base.h"
#include <QString>
#include <QStringList>

namespace CircuitSimulator
{
	// The options of CircuitSim, read with CommandLineParser as CircuitSimCli reads its own:
	// - `--profile <file.prof>` (also `-profile`, `--profile=<file>`): write an easy_profiler capture of the whole
	//   run to the file. Only the profile build (CircuitSim_profile) records one.
	// - `--run` (also `-run`): a flag; once the project has opened, the simulation starts (sim.start).
	// - `<project>`: the first argument that is neither an option nor an option's value is the project to open.
	//   As in CommandLineParser, an option without `=` takes the next argument as its value unless that one starts
	//   with `-`; a flag (`--run`) takes none.
	struct CIRCUIT_SIMULATOR_API AppArguments
	{
		QString project;
		QString profile;	// empty: no capture
		bool run = false;

		// `arguments` as QCoreApplication::arguments(): the first one is the program and is skipped.
		static AppArguments parse(const QStringList& arguments);
	};
}
