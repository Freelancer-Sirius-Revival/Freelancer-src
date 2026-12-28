// The entry points of the module: DllMain, CreateInstance, which builds a controller by its name,
// and DestroyInstance. The GCS clamp switch is here too.
//
// Retail: Content.dll.

#include "ContentInternal.h"
#include "StaticIDs.h"
#include "DefaultID.h"

#include <cstdio>
#include <cstring>
#include <string.h>

HMODULE g_ContentModule = nullptr;

// Variables local to this file.
namespace
{
    unsigned int s_NextContentTimerID = 1;
    bool s_ContentGcsClampEnabled = false;
} // namespace

unsigned int NextContentTimerID()
{
    return s_NextContentTimerID++;
}

void StartContentTimer(ContentControllerID controllerID, unsigned int timerID, float seconds,
                       unsigned int userData)
{
    pub::Controller::TimerExpired timer;
    timer.TimerID = timerID;
    timer.UserData = userData;
    pub::SetTimer(controllerID, timer, seconds);
}

// Retail: 0x06eeba10
void __cdecl ContentSetGcsClampEnabled(bool enabled)
{
    s_ContentGcsClampEnabled = enabled;
}

// Retail: 0x06eeba20
bool __cdecl ContentIsGcsClampEnabled()
{
    return s_ContentGcsClampEnabled;
}

// Retail: 0x06f5cf60
void __cdecl SpacePopSetGcsClampEnabled(bool enabled)
{
    ContentSetGcsClampEnabled(enabled);
}

IDLL::IDLL() = default;
IDLL::IDLL(IDLL const& other) = default;
IDLL& IDLL::operator=(IDLL const& other) = default;

IDLL::~IDLL()
{
}

// Types and helpers local to this file.
namespace
{
    typedef IDLL* (*CreateFactoryFn)(char const* name, ContentControllerID controllerID,
                                   void const* parms);

    struct FactoryEntry
    {
        char const* Name;
        CreateFactoryFn Create;
    };

    // The names are not case-sensitive. An unknown name gives null.
    FactoryEntry const FACTORIES[] = {
        { "GameSupport", &CreateGameSupport },
        { "SpaceSupport", &CreateSpaceSupport },
        { "BaseSupport", &CreateBaseSupport },
        { "DestroyMission", &CreateDestroyMission },
        { "SpacePop", &CreateSpacePop },
        { "BasePop", &CreateBasePop },
        { "StoryLauncher", &CreateStoryLauncher },
        { "Story", &CreateStory },
        { "Mission_01a", &CreateMission01a },
        { "Mission_01b", &CreateMission01b },
        { "Mission_02", &CreateChapterMission },
        { "Mission_03", &CreateChapterMission },
        { "Mission_04", &CreateChapterMission },
        { "Mission_05", &CreateChapterMission },
        { "Mission_06", &CreateChapterMission },
        { "Mission_07", &CreateChapterMission },
        { "Mission_08", &CreateChapterMission },
        { "Mission_09", &CreateChapterMission },
        { "Mission_10", &CreateChapterMission },
        { "Mission_11", &CreateChapterMission },
        { "Mission_12", &CreateChapterMission },
        { "Mission_13", &CreateMission13 },
        { "GenericMission", &CreateGenericMission },
    };

    int const FACTORY_COUNT = sizeof(FACTORIES) / sizeof(FACTORIES[0]);
    static_assert(FACTORY_COUNT == 23, "retail CreateInstance has 23 names");
} // namespace

// Retail: 0x06eeec50
IDLL* __cdecl CreateInstance(ContentControllerID controllerID, char const* name, void const* parms)
{
    for (int index = 0; index < FACTORY_COUNT; ++index)
    {
        if (_stricmp(name, FACTORIES[index].Name) == 0)
        {
            return FACTORIES[index].Create(FACTORIES[index].Name, controllerID, parms);
        }
    }

    return nullptr;
}

void __cdecl DestroyInstance(IDLL* instance)
{
    delete instance;
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID /*Reserved*/)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(instance);
        g_ContentModule = instance;
        return TRUE;
    }

    if (reason == DLL_PROCESS_DETACH)
    {
        g_ContentModule = nullptr;
        return TRUE;
    }

    return TRUE;
}
