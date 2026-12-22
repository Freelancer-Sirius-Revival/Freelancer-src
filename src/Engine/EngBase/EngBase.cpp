// DllMain and component registration (Engine, Animation, Hardpoint, ChannelArchetype) and
// the factory base class.
//
// The typed animation channels are in TypedChannel.cpp.
//
// Retail: EngBase.dll.

#include "X86Math/X86Math.h"
#include "EngBaseInternal.h"
#include "ReadFile/ReadFile.h"

#include <cmath>
#include <cstddef>
#include <cstring>
#include <map>
#include <new>

#pragma comment(lib, "dacom.lib")

// Helpers local to this file.
namespace
{
    // Consume the caller's factory reference even when DACOM is unavailable.
    void RegisterFactory(CDacomComponentFactory* factory, const char* name, unsigned long priority)
    {
        if (factory == nullptr)
            return;
        ICOManager* dacom = DACOM_Acquire();
        if (dacom != nullptr)
            dacom->RegisterComponent(factory, name, priority);
        factory->Release();
    }
} // namespace

void RegisterEngBaseComponents()
{
    RegisterFactory(new (std::nothrow) CAnimationFactory(NAME_ANIMATION), NAME_ANIMATION,
                    DACOM_REGISTER_PRIORITY_LOWER);
    RegisterFactory(new (std::nothrow) CChannelArchetypeFactory(NAME_CHANNEL_ARCHETYPE),
                    NAME_CHANNEL_ARCHETYPE, DACOM_REGISTER_PRIORITY_HIGHER);
    RegisterFactory(new (std::nothrow) CHardpointFactory(NAME_HARDPOINT), NAME_HARDPOINT,
                    DACOM_REGISTER_PRIORITY_HIGHER);
    RegisterFactory(new (std::nothrow) CEngineFactory(NAME_ENGINE), NAME_ENGINE,
                    DACOM_REGISTER_PRIORITY_LOWER);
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
