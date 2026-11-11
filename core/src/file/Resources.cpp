// @file Resources.cpp
// @brief initResources: Q_INIT_RESOURCE must be used outside any namespace.
#include "file/Resources.h"
#include <QtGlobal>

static void initStandardLibrary()
{
	Q_INIT_RESOURCE(standardLibrary);
}

namespace CircuitSimulator
{
	void initResources()
	{
		initStandardLibrary();
	}
}
