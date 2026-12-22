// ICliObjFactory, which creates the client's part of an archetype.
//
// The client implements it (CliArch.cpp). The server passes null to the loaders.
//
// Retail: Common.dll, Archetype::ICliObjFactory; implemented in freelancer.exe.

#pragma once

#include "Exports.h"

#include "Archetype.h"

namespace Archetype
{
    struct ICliObjFactory
    {
        virtual void Create(int typeID, ICliObj** out) = 0;
    };
}
