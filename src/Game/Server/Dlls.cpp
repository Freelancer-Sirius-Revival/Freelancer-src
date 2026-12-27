// Loads the client interface DLL and the controller DLLs (Content.dll). Keeps the list of the
// controllers, their heartbeats and the delivery of messages.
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
#include "Content/Content.h"
#include <cstddef>

using pub::Controller::Message;
using pub::Controller::SendToAll;

// Variables local to this file.
namespace
{
    IClient* s_LoadedClientInterface = nullptr;

    IChatClient* s_LoadedChatClientInterface = nullptr;

    // The interfaces of the loaded DLL. The server uses g_ClientInterface and
    // g_ChatClientInterface, which Startup copies from here.
    HMODULE s_ClientDll = nullptr;

    // `path` of [Initial SP DLLs] or [Initial MP DLLs]: the folder of all controller DLLs without a
    // full path.
    char s_ControllerDllPath[MAX_PATH] = {0};
} // namespace

// null when the DLL cannot be loaded or has no GetClientInterface.
// Retail: 0x06d43340
IClient* Server_LoadClientDll(const char* modulePath)
{
    s_ClientDll = LoadLibraryA(modulePath);
    if (!s_ClientDll)
        return s_LoadedClientInterface;
    typedef IClient* (__cdecl *GetClientInterfaceFn)();
    typedef IChatClient* (__cdecl *GetChatClientInterfaceFn)();
    GetClientInterfaceFn getClientInterface = (GetClientInterfaceFn)GetProcAddress(s_ClientDll, "GetClientInterface");
    if (getClientInterface != nullptr)
        s_LoadedClientInterface = getClientInterface();
    GetChatClientInterfaceFn getChatClientInterface = (GetChatClientInterfaceFn)GetProcAddress(s_ClientDll, "GetChatClientInterface");
    if (getChatClientInterface != nullptr)
        s_LoadedChatClientInterface = getChatClientInterface();
    return s_LoadedClientInterface;
}

// Does not clear g_ClientInterface and g_ChatClientInterface.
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

struct LoadedController
{
    IDLL* InterfacePtr;           // made by CreateInstance
    HMODULE ModuleHandle;
    float HeartbeatPeriod;        // in seconds; negative for none
    float HeartbeatAccum;         // time since the last heartbeat
    ContentControllerID ID;
    pub::Controller::Priority Priority;  // the order in the list
};

// Helpers local to this file.
namespace
{
    // Sorted by priority. A list, because a controller can create another one while the list is
    // walked.
    std::list<LoadedController> s_ActiveControllers;

    // Controllers created during a heartbeat or a broadcast.
    std::list<LoadedController> s_DeferredControllers;

    // Finds controllers that wait too.
    // Retail: 0x06d43600
    LoadedController* Server_ControllerFind(ContentControllerID controllerID)
    {
        for (LoadedController& controller : s_ActiveControllers)
        {
            if (controller.ID == controllerID) return &controller;
        }
        for (LoadedController& controller : s_DeferredControllers)
        {
            if (controller.ID == controllerID) return &controller;
        }
        return nullptr;
    }

    // In front of the first controller with the same or a higher value.
    std::list<LoadedController>::iterator FindPriorityPosition(pub::Controller::Priority priority)
    {
        return std::find_if(s_ActiveControllers.begin(), s_ActiveControllers.end(),
            [priority](LoadedController const& controller) { return controller.Priority >= priority; });
    }

    // Must run only after the last nested heartbeat or broadcast.
    void Server_ControllerDrainDeferred()
    {
        while (!s_DeferredControllers.empty())
        {
            s_ActiveControllers.splice(FindPriorityPosition(s_DeferredControllers.front().Priority),
                                       s_DeferredControllers, s_DeferredControllers.begin());
        }
    }

    // Controllers to destroy. They stay in the active list until the next heartbeat, because one
    // of their functions can still be running.
    std::list<std::list<LoadedController>::iterator> s_DestroyPending;

    unsigned int s_ReentrancyGuard = 0;
} // namespace

typedef decltype(&DestroyInstance) ControllerDestroyInstanceFn;

namespace
{
    // Does nothing for a DLL without DestroyInstance.
    void DestroyControllerInstance(HMODULE mod, IDLL* instance)
    {
        ControllerDestroyInstanceFn DestroyInstance =
            (ControllerDestroyInstanceFn)GetProcAddress(mod, "DestroyInstance");
        if (DestroyInstance != nullptr)
            DestroyInstance(instance);
    }

    void DestroyPendingControllers()
    {
        for (std::list<LoadedController>::iterator const controller : s_DestroyPending)
        {
            DestroyControllerInstance(controller->ModuleHandle, controller->InterfacePtr);
            char moduleName[MAX_PATH];
            GetModuleFileNameA(controller->ModuleHandle, moduleName, MAX_PATH);
            FreeLibrary(controller->ModuleHandle);
            s_ActiveControllers.erase(controller);
        }
        s_DestroyPending.clear();
    }

    // One heartbeat for all periods that have passed. The function can change the period of its
    // controller.
    void UpdateControllerHeartbeat(LoadedController& controller, float dt)
    {
        if (controller.HeartbeatPeriod < 0.0f)
            return;

        // The sum must not be rounded for the test.
        double const elapsed = (double)dt + (double)controller.HeartbeatAccum;
        controller.HeartbeatAccum = (float)elapsed;
        double const period = (double)controller.HeartbeatPeriod;
        if (elapsed < period)
            return;

        pub::Controller::MessageRecord<Message::HEARTBEAT>::Type heartbeatSeconds =
            (float)(floor(elapsed / period) * period);
        controller.InterfacePtr->HandleMessage(Message::HEARTBEAT, &heartbeatSeconds);
        controller.HeartbeatAccum -= heartbeatSeconds;
    }
} // namespace

// Destroys the waiting controllers, then runs the heartbeats.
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

// Retail: 0x06d43820
extern "C" bool __cdecl Server_ControllerExists(const ContentControllerID& controllerID)
{
    return Server_ControllerFind(controllerID) != nullptr;
}

typedef decltype(&CreateInstance) ControllerCreateInstanceFn;

// Loads the DLL and creates the controller. 0 on a failure, which leaves out a DLL that is
// missing or that does not export CreateInstance.
// Retail: 0x06d43ce0
ContentControllerID Server_ControllerCreate(const char* dllPath, const char* instanceName,
                                            void const* parms, pub::Controller::Priority priority)
{
    ContentControllerID const controllerID =
        (ContentControllerID)FLIDMaker::GetInstance()->AllocateObjectID();
    if (controllerID == NO_CONTROLLER_ID) return NO_CONTROLLER_ID;

    HMODULE mod = pub::DLLLoadLibrary(dllPath);
    if (mod == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: failed create DLL instance '%s' (make sure file exists)\n",
              __FILE__, __LINE__, dllPath);
        return NO_CONTROLLER_ID;
    }

    ControllerCreateInstanceFn CreateInstance =
        (ControllerCreateInstanceFn)GetProcAddress(mod, "CreateInstance");
    if (CreateInstance == nullptr)
    {
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: DLL '%s' does not export CreateInstance; its controller '%s' is "
                "left out\n",
                __FILE__, __LINE__, dllPath, instanceName);
        FreeLibrary(mod);
        return NO_CONTROLLER_ID;
    }

    const bool deferred = (s_ReentrancyGuard != 0);
    std::list<LoadedController>& controllers = deferred ? s_DeferredControllers : s_ActiveControllers;
    std::list<LoadedController>::iterator const controller = controllers.insert(
        deferred ? controllers.end() : FindPriorityPosition(priority),
        { nullptr, mod, pub::Controller::HEARTBEAT_OFF, 0.0f, controllerID, priority });

    RefreshLoadingProgress();
    char moduleName[MAX_PATH];
    GetModuleFileNameA(mod, moduleName, MAX_PATH);
    controller->InterfacePtr = CreateInstance(controllerID, instanceName, parms);
    if (controller->InterfacePtr != nullptr) return controllerID;

    DestroyControllerInstance(mod, controller->InterfacePtr);
    GetModuleFileNameA(mod, moduleName, MAX_PATH);
    FreeLibrary(mod);
    controllers.erase(controller);
    return NO_CONTROLLER_ID;
}

// Reads [Initial SP DLLs] or [Initial MP DLLs]. An unknown priority takes that of the row before,
// or HIGHEST in the first row.
// Retail: 0x06d43840
void Server_LoadInitialDlls(const char* iniPath)
{
    struct PriorityRow { const char* Name; pub::Controller::Priority Value; };
    static const PriorityRow priorityTable[] = {
        { "HIGHEST", pub::Controller::HIGHEST }, { "ABOVE_NORMAL", pub::Controller::ABOVE_NORMAL },
        { "NORMAL", pub::Controller::NORMAL }, { "BELOW_NORMAL", pub::Controller::BELOW_NORMAL },
        { "LOWEST", pub::Controller::LOWEST },
    };
    // Cuts src to size - 1 characters.
    struct Bounded
    {
        static void Copy(char* dst, unsigned int size, const char* src)
        {
            unsigned int len = (unsigned int)strlen(src);
            if (len >= size) len = size - 1;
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
                        s_ControllerDllPath[0] = '\0';
                    }
                    else
                    {
                        Bounded::Copy(s_ControllerDllPath, sizeof(s_ControllerDllPath), pathValue);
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

// Sends to one controller, or to all for NO_CONTROLLER_ID. PUB_RESULT_NOT_FOUND for an unknown
// controller.
// Retail: 0x06d44080
int Server_ControllerDispatch(ContentControllerID controllerID, Message msgID, const void* msgData)
{
    RefreshLoadingProgress();
    if (!IsSetID(controllerID))
    {
        s_ReentrancyGuard++;
        for (LoadedController const& controller : s_ActiveControllers)
            controller.InterfacePtr->HandleMessage(msgID, msgData);
        s_ReentrancyGuard--;
        if (s_ReentrancyGuard == 0)
            Server_ControllerDrainDeferred();
        return 0;
    }
    LoadedController const* controller = Server_ControllerFind(controllerID);
    if (controller == nullptr) return PUB_RESULT_NOT_FOUND;
    controller->InterfacePtr->HandleMessage(msgID, msgData);
    return 0;
}

// Sends CONTROLLER_DESTROYED. The next heartbeat pass destroys the controller, so a broadcast can
// go on. A controller that still waits for its insertion is not found.
// Retail: 0x06d43f70
void Server_ControllerDestroy(ContentControllerID controllerID)
{
    for (std::list<LoadedController>::iterator const controller : s_DestroyPending)
    {
        if (controller->ID == controllerID) return;
    }
    for (std::list<LoadedController>::iterator controller = s_ActiveControllers.begin();
         controller != s_ActiveControllers.end(); ++controller)
    {
        if (controller->ID == controllerID)
        {
            s_DestroyPending.push_back(controller);
            SendToAll<Message::CONTROLLER_DESTROYED>(controller->ID);
        }
    }
}

// Destroys all controllers, the newest first.
// Retail: 0x06d43c00
void Server_ControllerCleanup()
{
    s_ActiveControllers.sort([](LoadedController const& a, LoadedController const& b) { return a.ID < b.ID; });
    for (std::list<LoadedController>::reverse_iterator controller = s_ActiveControllers.rbegin();
         controller != s_ActiveControllers.rend(); ++controller)
    {
        Server_ControllerDestroy(controller->ID);
    }
    Server_UpdateControllers(0.0f);
}

namespace pub
{

// A name without a full path is looked up in s_ControllerDllPath.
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
        _makepath(joined, nullptr, s_ControllerDllPath, dllPath, nullptr);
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

namespace Controller
{

SERVER_API ContentControllerID __cdecl Create(const char* dllPath, const char* instanceName,
                            const CCreateParms* createParms, Priority priority)
{
    return Server_ControllerCreate(dllPath, instanceName, (void*)createParms, priority);
}

SERVER_API void __cdecl Destroy(ContentControllerID controllerID)
{
    Server_ControllerDestroy(controllerID);
}

} // namespace Controller
} // namespace pub

// The first heartbeat comes at a random time, so that not all controllers run in the same frame.
// Retail: 0x06d44030
extern "C" int __cdecl Server_ControllerSetHeartbeat(ContentControllerID controllerID, float interval)
{
    LoadedController* controller = Server_ControllerFind(controllerID);
    if (controller == nullptr) return PUB_RESULT_NOT_FOUND;
    controller->HeartbeatPeriod = interval;
    controller->HeartbeatAccum = (float)rand() * RAND_SCALE_FLOAT * interval;
    return 0;
}

namespace pub
{
namespace Controller
{

SERVER_API int __cdecl SetHeartbeatInterval(const ContentControllerID& controllerID, float interval)
{
    return Server_ControllerSetHeartbeat(controllerID, interval);
}

SERVER_API int __cdecl _SendMessage(const ContentControllerID& controllerID, Message msgID, const void* msgData)
{
    return Server_ControllerDispatch(controllerID, msgID, msgData);
}

} // namespace Controller
} // namespace pub
