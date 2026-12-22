// Loading of the DLLs the server hosts: the client interface DLL (GetClientInterface and
// GetChatClientInterface), and the controller DLLs (Content.dll) with the controller list, the
// heartbeat walk and message dispatch behind pub::Controller and pub::DLLLoadLibrary.
//
// Retail: Server.dll, Server\dlls.cpp.

#include "Server/Pub.h"
#include "Common/FLIDMaker.h"
#include "Common/Archetype.h"
#include "Common/Reputation.h"
#include "Common/IObjDB.h"
#include "Common/Object.h"
#include "Server/Exports.h"
#include "Server/SpaceObjInfo.h"
#include "Common/PhySys.h"
#include "Common/CmnMisc.h"
#include "RPC/IClient.h"
#include "Common/AsteroidSystem.h"
#include "ServerInternal.h"
#include "Space/SrvGameObject.h"
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <list>
#include <cstdlib>
#include "Server/IServerImpl.h"
#include "Common/INIReader.h"
#include "Server/Controller.h"
#include "Content/Content.h"   // IDLL, CreateInstance / DestroyInstance (controller DLL entry points)
#include <cstddef>

// Variables local to this file.
namespace
{
    IClient* s_LoadedClientInterface = nullptr;

    IChatClient* s_LoadedChatClientInterface = nullptr;

    // There are TWO pairs of client-interface pointers: the pair as loaded from the
    // client DLL (here), and the live pair every caller uses. Startup copies the loaded
    // pair into the live pair; Server_FreeClientDll clears only the loaded pair. Shutdown
    // zeroes the live IClient and never the live IChatClient.
    HMODULE s_ClientDll = nullptr;
} // namespace

// The module handle is stored even when LoadLibraryA fails. Startup ignores the return value.
// Retail: 0x06d43340
IClient* Server_LoadClientDll(const char* modulePath)
{
    s_ClientDll = LoadLibraryA(modulePath);
    if (!s_ClientDll)
        return s_LoadedClientInterface;
    typedef IClient* (__cdecl *GetClientInterfaceFn)();
    typedef IChatClient* (__cdecl *GetChatClientInterfaceFn)();
    // A DLL without one of the exports (a wrong path in the data) leaves that interface null,
    // as a DLL that does not load leaves both.
    GetClientInterfaceFn getClientInterface = (GetClientInterfaceFn)GetProcAddress(s_ClientDll, "GetClientInterface");
    if (getClientInterface != nullptr)
        s_LoadedClientInterface = getClientInterface();
    GetChatClientInterfaceFn getChatClientInterface = (GetChatClientInterfaceFn)GetProcAddress(s_ClientDll, "GetChatClientInterface");
    if (getChatClientInterface != nullptr)
        s_LoadedChatClientInterface = getChatClientInterface();
    return s_LoadedClientInterface;
}

// Only the LOADED pair is cleared; Shutdown zeroes the live IClient, and the
// live IChatClient is never zeroed.
// Retail: 0x06d43390
void Server_FreeClientDll()
{
    if (!s_ClientDll)
        return;
    FreeLibrary(s_ClientDll);
    s_ClientDll = nullptr;
    s_LoadedClientInterface = nullptr;
    s_LoadedChatClientInterface = nullptr;
}

// Retail: 0x06d433c0
IChatClient* Server_GetLoadedChatClientInterface()
{
    return s_LoadedChatClientInterface;
}

// Retail: 0x06d433d0
IClient* Server_GetLoadedClientInterface()
{
    return s_LoadedClientInterface;
}

// The path value of the [Initial SP/MP DLLs] section,
// empty until it is read. pub::DLLLoadLibrary (below) reads it as the directory for every relative
// controller DLL name, so it keeps its value for the rest of the session.
char g_DllPath[MAX_PATH] = {0};

// Controller / timer / physics infrastructure.

// One loaded controller instance.
struct LoadedController
{
    IDLL* InterfacePtr;           // CreateInstance result (Content.dll's IDLL)
    HMODULE ModuleHandle;
    float HeartbeatPeriod;        // seconds between Heartbeat messages; < 0 = none
    float HeartbeatAccum;         // time accumulated towards the next one
    unsigned int Flid;            // unique controller ID
    pub::Controller::Priority Priority;  // sort order
};

// Helpers local to this file.
namespace
{
    // The controllers in the order of their priority. A message handler can create a controller, so the lists can grow
    // while they are walked.
    std::list<LoadedController> s_ActiveControllers;

    // The controllers created during a heartbeat walk or a broadcast, in the order of their creation.
    std::list<LoadedController> s_DeferredControllers;

    // Searches the active list, then the deferred list, so a controller created
    // during a broadcast is already addressable.
    // Retail: 0x06d43600
    LoadedController* Server_ControllerFind(unsigned int flid)
    {
        for (LoadedController& controller : s_ActiveControllers)
        {
            if (controller.Flid == flid) return &controller;
        }
        for (LoadedController& controller : s_DeferredControllers)
        {
            if (controller.Flid == flid) return &controller;
        }
        return nullptr;
    }

    // The place of a new controller in the active list: before the first one with the same or a higher priority value.
    std::list<LoadedController>::iterator FindPriorityPosition(pub::Controller::Priority priority)
    {
        return std::find_if(s_ActiveControllers.begin(), s_ActiveControllers.end(),
            [priority](LoadedController const& controller) { return controller.Priority >= priority; });
    }

    // After the outermost heartbeat or broadcast, inserts deferred controllers by priority.
    void Server_ControllerDrainDeferred()
    {
        while (!s_DeferredControllers.empty())
        {
            s_ActiveControllers.splice(FindPriorityPosition(s_DeferredControllers.front().Priority),
                                       s_DeferredControllers, s_DeferredControllers.begin());
        }
    }

    // The active controllers to destroy. They stay in the active list until the callbacks have returned from the
    // current broadcast.
    std::list<std::list<LoadedController>::iterator> s_DestroyPending;

    unsigned int s_ReentrancyGuard = 0;
} // namespace

typedef decltype(&DestroyInstance) ControllerDestroyInstanceFn;

namespace
{
    void DestroyPendingControllers()
    {
        for (std::list<LoadedController>::iterator const controller : s_DestroyPending)
        {
            ControllerDestroyInstanceFn DestroyInstance =
                (ControllerDestroyInstanceFn)GetProcAddress(controller->ModuleHandle, "DestroyInstance");
            DestroyInstance(controller->InterfacePtr);
            char moduleName[MAX_PATH];
            GetModuleFileNameA(controller->ModuleHandle, moduleName, MAX_PATH);
            FreeLibrary(controller->ModuleHandle);
            s_ActiveControllers.erase(controller);
        }
        s_DestroyPending.clear();
    }

    // One callback covers all complete periods. Subtract them after the callback,
    // which can change the controller's heartbeat settings.
    void UpdateControllerHeartbeat(LoadedController& controller, float dt)
    {
        if (!(controller.HeartbeatPeriod >= 0.0f))
            return;

        // Test the unrounded sum, but keep the accumulator in single precision.
        double const elapsed = (double)dt + (double)controller.HeartbeatAccum;
        controller.HeartbeatAccum = (float)elapsed;
        double const period = (double)controller.HeartbeatPeriod;
        if (!(elapsed >= period))
            return;

        float heartbeatSeconds = (float)(floor(elapsed / period) * period);
        controller.InterfacePtr->HandleMessage(pub::Controller::Message::HEARTBEAT, &heartbeatSeconds);
        controller.HeartbeatAccum -= heartbeatSeconds;
    }
} // namespace

// Defer new controllers until the outermost heartbeat or broadcast has finished.
// Retail: 0x06d43680
void Server_UpdateControllers(float dt)
{
    DestroyPendingControllers();

    s_ReentrancyGuard++;
    for (LoadedController& controller : s_ActiveControllers)
        UpdateControllerHeartbeat(controller, dt);
    s_ReentrancyGuard--;
    if (s_ReentrancyGuard == 0)
        Server_ControllerDrainDeferred();
}

// Whether this flid is a live or pending controller.
// Retail: 0x06d43820
extern "C" bool __cdecl Server_ControllerExists(const unsigned int& flid)
{
    return Server_ControllerFind(flid) != nullptr;
}

// Controller DLL entry points CreateInstance(Flid, Name, Parms) and
// DestroyInstance(Interface). They are resolved with GetProcAddress; the
// only controller DLL ever named is Content.dll, so the pointer types come from Content.h.
typedef decltype(&CreateInstance) ControllerCreateInstanceFn;

// The body of pub::Controller::Create. A failed DLLLoadLibrary FDUMPs and returns 0, so a
// freelancer.ini DLL entry that names a missing file is skipped. The controller goes to the deferred list during a broadcast, else
// into the active list by its priority. GetModuleFileNameA's result is unused.
// Neither GetProcAddress result is tested before the call; a null instance is destroyed,
// unloaded and unlinked, returning 0.
// Retail: 0x06d43ce0
unsigned int Server_ControllerCreate(const char* dllPath, const char* instanceName,
                                             void* parms, pub::Controller::Priority priority)
{
    unsigned int flid = FLIDMaker::GetInstance()->AllocateObjectID();
    if (flid == 0) return 0;

    HMODULE mod = pub::DLLLoadLibrary(dllPath);
    if (mod == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: failed create DLL instance '%s' (make sure file exists)\n",
              __FILE__, __LINE__, dllPath);
        return 0;
    }

    const bool deferred = (s_ReentrancyGuard != 0);
    std::list<LoadedController>& controllers = deferred ? s_DeferredControllers : s_ActiveControllers;
    std::list<LoadedController>::iterator const controller = controllers.insert(
        deferred ? controllers.end() : FindPriorityPosition(priority),
        { nullptr, mod, pub::Controller::HEARTBEAT_OFF, 0.0f, flid, priority });

    RefreshLoadingProgress();
    char moduleName[MAX_PATH];
    GetModuleFileNameA(mod, moduleName, MAX_PATH);
    ControllerCreateInstanceFn CreateInstance =
        (ControllerCreateInstanceFn)GetProcAddress(mod, "CreateInstance");
    controller->InterfacePtr = CreateInstance(flid, instanceName, parms);
    if (controller->InterfacePtr != nullptr) return flid;

    ControllerDestroyInstanceFn DestroyInstance =
        (ControllerDestroyInstanceFn)GetProcAddress(mod, "DestroyInstance");
    DestroyInstance(controller->InterfacePtr);
    GetModuleFileNameA(mod, moduleName, MAX_PATH);
    FreeLibrary(mod);
    controllers.erase(controller);
    return 0;
}

// Startup passes the INI path. The priority word is looked up in the 5-row name/value
// table. No match leaves the priority holding whatever it held before: the previous row's
// priority, or HIGHEST for the first row.
// Retail: 0x06d43840
void Server_LoadInitialDlls(const char* iniPath)
{
    struct PriorityRow { const char* Name; pub::Controller::Priority Value; };
    static const PriorityRow priorityTable[] = {
        { "HIGHEST", pub::Controller::HIGHEST }, { "ABOVE_NORMAL", pub::Controller::ABOVE_NORMAL },
        { "NORMAL", pub::Controller::NORMAL }, { "BELOW_NORMAL", pub::Controller::BELOW_NORMAL },
        { "LOWEST", pub::Controller::LOWEST },
    };
    // Copies min(strlen, size-1) chars and terminates. src must not be null.
    struct Bounded
    {
        static void Copy(char* dst, unsigned int size, const char* src)
        {
            unsigned int len = (unsigned int)strlen(src);
            if (!(len < size)) len = size - 1;
            memcpy(dst, src, len);
            dst[len] = '\0';
        }
    };

    INIReader reader;
    pub::Controller::Priority priority = pub::Controller::HIGHEST;
    if (!reader.Open(iniPath, false) || !reader.ReadHeader())
        return;
    do
    {
        RefreshLoadingProgress();
        if ((reader.IsHeader("Initial SP DLLs") && SinglePlayer()) ||
            (reader.IsHeader("Initial MP DLLs") && !SinglePlayer()))
        {
            while (reader.ReadValue())
            {
                if (reader.IsValue("path"))
                {
                    const char* pathValue = reader.GetValueString();
                    if (pathValue == nullptr)
                    {
                        g_DllPath[0] = '\0';
                    }
                    else
                    {
                        Bounded::Copy(g_DllPath, sizeof(g_DllPath), pathValue);
                    }
                }
                else if (reader.IsValue("DLL"))
                {
                    char dllName[MAX_PATH];
                    char interfaceName[MAX_PATH];
                    char priorityName[0x20];
                    const char* value = reader.GetValueString(0);
                    dllName[0] = '\0';
                    if (value != nullptr) Bounded::Copy(dllName, sizeof(dllName), value);
                    value = reader.GetValueString(1);
                    interfaceName[0] = '\0';
                    if (value != nullptr) Bounded::Copy(interfaceName, sizeof(interfaceName), value);
                    value = reader.GetValueString(2);
                    priorityName[0] = '\0';
                    if (value != nullptr) Bounded::Copy(priorityName, sizeof(priorityName), value);
                    for (unsigned int row = 0; row < sizeof(priorityTable) / sizeof(priorityTable[0]); ++row)
                    {
                        if (_stricmp(priorityTable[row].Name, priorityName) == 0)
                        {
                            priority = priorityTable[row].Value;
                            break;
                        }
                    }
                    Server_ControllerCreate(dllName, interfaceName, nullptr, priority);
                }
            }
        }
    } while (reader.ReadHeader());
}

// The dispatch core behind pub::Controller::_SendMessage. A zero (masked) flid broadcasts to
// every controller under the re-entrancy guard, draining the deferred-create queue when it drops
// back to zero; otherwise the target is looked up (PUB_RESULT_NOT_FOUND when missing).
// IDLL::HandleMessage is the only entry point Server.dll calls on Content.dll's IDLL; teardown
// goes through DestroyInstance, never the destructor.
// Retail: 0x06d44080
extern "C" int __cdecl Server_ControllerDispatch(unsigned int flid, pub::Controller::Message msgID,
                                                 const void* msgData)
{
    RefreshLoadingProgress();
    if (!IsSetID(flid))
    {
        s_ReentrancyGuard++;
        for (LoadedController& controller : s_ActiveControllers)
            controller.InterfacePtr->HandleMessage(msgID, msgData);
        s_ReentrancyGuard--;
        if (s_ReentrancyGuard == 0)
            Server_ControllerDrainDeferred();
        return 0;
    }
    LoadedController* controller = Server_ControllerFind(flid);
    if (controller == nullptr) return PUB_RESULT_NOT_FOUND;
    controller->InterfacePtr->HandleMessage(msgID, msgData);
    return 0;
}

// The body of pub::Controller::Destroy. Queues every active controller with that flid and
// broadcasts CONTROLLER_DESTROYED. Nothing is unlinked or unloaded here -- that happens at
// the top of the next heartbeat walk (Server_UpdateControllers), so a broadcast in progress never
// sees a freed controller. The deferred-create list is not searched.
// Retail: 0x06d43f70
void Server_ControllerDestroy(unsigned int flid)
{
    for (std::list<LoadedController>::iterator const controller : s_DestroyPending)
    {
        if (controller->Flid == flid) return;
    }
    for (std::list<LoadedController>::iterator controller = s_ActiveControllers.begin();
         controller != s_ActiveControllers.end(); ++controller)
    {
        if (controller->Flid == flid)
        {
            s_DestroyPending.push_back(controller);
            unsigned int destroyedFlid = controller->Flid;
            Server_ControllerDispatch(0, pub::Controller::Message::CONTROLLER_DESTROYED, &destroyedFlid);
        }
    }
}

// Called by Shutdown: sorts the active list by flid (unsigned, stable), destroys every
// controller from the last one back, then one heartbeat walk with 0.0 tears down
// everything Destroy just queued. The deferred-create list is left alone.
// Retail: 0x06d43c00
void Server_ControllerCleanup()
{
    s_ActiveControllers.sort([](LoadedController const& a, LoadedController const& b) { return a.Flid < b.Flid; });
    for (std::list<LoadedController>::reverse_iterator controller = s_ActiveControllers.rbegin();
         controller != s_ActiveControllers.rend(); ++controller)
    {
        Server_ControllerDestroy(controller->Flid);
    }
    Server_UpdateControllers(0.0f);
}

namespace pub
{

// A relative path is resolved against the [Initial * DLLs] `path` (g_DllPath).
// Retail: 0x06d43c40
SERVER_API HINSTANCE __cdecl DLLLoadLibrary(const char* dllPath)
{
    char fullPath[MAX_PATH];
    if (dllPath[0] == '\\' || dllPath[1] == ':')
    {
        strcpy(fullPath, dllPath);
    }
    else
    {
        char joined[MAX_PATH];
        _makepath(joined, nullptr, g_DllPath, dllPath, nullptr);
        _fullpath(fullPath, joined, MAX_PATH);
    }
    HMODULE module = LoadLibraryA(fullPath);
    if (module == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: failed to load mission DLL '%s'\n",
              __FILE__, __LINE__, fullPath);
    }
    return module;
}

// ===========================================================================
// pub::Controller exports
// ===========================================================================

namespace Controller
{

SERVER_API unsigned int __cdecl Create(const char* dllPath, const char* instanceName,
                            const CCreateParms* createParms, Priority priority)
{
    return Server_ControllerCreate(dllPath, instanceName, (void*)createParms, priority);
}

SERVER_API void __cdecl Destroy(unsigned int flid)
{
    Server_ControllerDestroy(flid);
}

} // namespace Controller
} // namespace pub

// The body of pub::Controller::SetHeartbeatInterval: HeartbeatPeriod = interval (also the
// gate: the heartbeat walk runs the controller when it is >= 0.0), HeartbeatAccum =
// rand() / 32768 * interval, so freshly configured controllers do not all fire on the
// same frame; PUB_RESULT_NOT_FOUND when not found.
// Retail: 0x06d44030
extern "C" int __cdecl Server_ControllerSetHeartbeat(unsigned int flid, float interval)
{
    LoadedController* controller = Server_ControllerFind(flid);
    if (controller == nullptr) return PUB_RESULT_NOT_FOUND;
    controller->HeartbeatPeriod = interval;
    controller->HeartbeatAccum = (float)rand() * RAND_SCALE_FLOAT * interval;
    return 0;
}

namespace pub
{
namespace Controller
{

// Sets the controller's interval and a random phase rand() * 2^-15 * interval;
// PUB_RESULT_NOT_FOUND when the controller is not found. No controller message is sent.
SERVER_API int __cdecl SetHeartbeatInterval(const unsigned int& flid, float interval)
{
    return Server_ControllerSetHeartbeat(flid, interval);
}

// Flid 0 is the broadcast arm, the one every bare "send message N" in Server.dll uses.
SERVER_API int __cdecl _SendMessage(const unsigned int& flid, Message msgID, const void* msgData)
{
    return Server_ControllerDispatch(flid, msgID, msgData);
}

} // namespace Controller
} // namespace pub
