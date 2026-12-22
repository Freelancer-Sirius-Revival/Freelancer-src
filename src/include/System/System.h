// ISystemContainer: loads the components of the [System] section of DACOM.INI and passes interface
// queries on to them.
//
// Retail: system.dll, ISystemContainer.

#pragma once

#include "DACOM/DACOM.h"

struct ISystemContainer : IAggregateComponent
{
    virtual Genresult DACOM_API Shutdown() = 0;
    // Creates the components. A container that is not aggregated also initializes them. A component
    // that cannot be loaded is only logged.
    virtual Genresult DACOM_API LoadSystemComponents() = 0;
    // Releases the components without calling Shutdown.
    virtual Genresult DACOM_API UnloadSystemComponents() = 0;
    // Creates one more component. The caller has to initialize it.
    virtual Genresult DACOM_API AddComponent(ComponentDesc* desc) = 0;
};
