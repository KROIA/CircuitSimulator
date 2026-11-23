// @file Resources.cpp
// @brief initResources: Q_INIT_RESOURCE must be used outside any namespace.
#include "file/Resources.h"
#include <QtGlobal>

static void initBuiltInResources()
{
	Q_INIT_RESOURCE(standardLibrary);
	Q_INIT_RESOURCE(licence);
}

namespace CircuitSimulator
{
	void initResources()
	{
		initBuiltInResources();
	}
}
