// ISystemContainer: the aggregate that loads and initializes the components of the System section
// of the DACOM profile.
//
// Shutdown is shared with ISystemComponent::Shutdown.
//
// Retail: system.dll, ISystemContainer.

#pragma once

#include "DACOM/DACOM.h"

// Aggregate that loads and initializes the components in the System profile section.
struct ISystemContainer : IAggregateComponent
{
    // Shared with ISystemComponent::Shutdown (src/Engine/System/SystemContainer.cpp).
    virtual Genresult DACOM_API Shutdown() = 0;
    // Standalone containers also initialize the children. Individual load failures are logged.
    virtual Genresult DACOM_API LoadSystemComponents() = 0;
    // Release children in load order without calling Shutdown.
    virtual Genresult DACOM_API UnloadSystemComponents() = 0;
    // Temporarily replace Outer and InnerOut in an AggregatedComponentDesc to attach one child.
    // The caller still has to initialize it.
    virtual Genresult DACOM_API AddComponent(ComponentDesc* desc) = 0;
};
