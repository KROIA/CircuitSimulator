// @file Diagnostic.h
// @brief One finding type for ERC, compile, runtime and test results (03-simulation-engine section 7).
#pragma once

#include "model/Definition.h"
#include <QStringList>

namespace CircuitSimulator
{
	struct Diagnostic
	{
		enum class Severity
		{
			Info,
			Warning,
			Error
		};
		enum class Source
		{
			Erc,
			Compile,
			Runtime,
			Test,
			File,
			Edit,
			Command	// a command that could not run (unknown, disabled, bad arguments)
		};
		struct Location
		{
			QUuid definition;
			Id element = 0;					// sheet, instance, wire, device or pin inside the definition
			// Instance ids from the compiled root; empty = no particular instance. A runtime location carries the path of
			// the block instance that holds the element; a compile or ERC location the element's own path (its last id
			// is the element, as compile() reports it).
			std::vector<Id> instancePath;
		};

		Severity severity = Severity::Error;
		QString code;			// stable key, e.g. "erc.unconnectedPin"; the localized message is looked up by it
		QStringList arguments;	// fill %1, %2, ... of the message
		std::vector<Location> locations;
		Source source = Source::Erc;
		double time = 0.0;		// simulation time in seconds, runtime only
	};
}
