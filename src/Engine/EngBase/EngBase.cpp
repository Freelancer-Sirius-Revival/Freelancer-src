// DllMain and component registration (Engine, Animation, Hardpoint, ChannelArchetype).
//
// The typed animation channels are in TypedChannel.cpp.
//
// Retail: EngBase.dll.

#include "X86Math/X86Math.h"
#include "EngBaseInternal.h"
#include "HardpointObject.h"
#include "ReadFile/ReadFile.h"
#include "DACOM/DacomComponentFactory.h"

#include <cmath>
#include <cstddef>
#include <cstring>
#include <map>
#include <new>

#pragma comment(lib, "dacom.lib")

void RegisterEngBaseComponents()
{
    RegisterComponentFactory<CComponentFactoryOf<CAnimationObject, IAnimation2, EngineComponentDesc>>(
        NAME_ANIMATION, DACOM_REGISTER_PRIORITY_LOWER);
    RegisterComponentFactory<CComponentFactoryOf<CChannelArchetypeObject, IChannelArchetype, ComponentDesc>>(
        NAME_CHANNEL_ARCHETYPE, DACOM_REGISTER_PRIORITY_HIGHER);
    RegisterComponentFactory<CComponentFactoryOf<CHardpointObject, IHardpoint, EngineComponentDesc>>(
        NAME_HARDPOINT, DACOM_REGISTER_PRIORITY_HIGHER);
    RegisterComponentFactory<CComponentFactoryOf<CEngineObject, IEngine, ComponentDesc>>(
        NAME_ENGINE, DACOM_REGISTER_PRIORITY_LOWER);
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID Reserved)
{
    (void)Reserved;
    if (reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(module);
        RegisterEngBaseComponents();
    }
    return TRUE;
}
