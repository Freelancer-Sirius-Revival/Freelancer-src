// Startup and shutdown of the DALib module: creates the DACOM system container from the INI
// file, queries the engine interfaces (sound, streamer, renderer, libraries) and keeps them in
// DALib's globals.
//
// DALib::Startup, OpenData, CloseData and Shutdown are the entry points; DllMain only records
// the module handle.
//
// Retail: DALib.dll, DALib\DALib.cpp, class DALib.

#include "DALib/DALib.h"
#include "Deformable2/IDeformable.h"
#include "Render/IRenderPipeline.h"
#include "DACOM/DACOM.h"
#include "Alchemy/Alchemy.h"
#include "SoundManager/SoundManager.h"
#include "SoundStreamer/SoundStreamer.h"
#include "System/System.h"
#include "ReadFile/ReadFile.h"

#include <io.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unknwn.h>

// Helpers local to this file.
namespace
{
    // Debug print: vsprintf into a 0x100-byte stack buffer (unbounded) and OutputDebugStringA.
    // Retail: 0x065c15d0
    void DebugPrint(const char* format, ...)
    {
        char buffer[0x100];
        va_list args;
        va_start(args, format);
        vsprintf(buffer, format, args);
        va_end(args);
        OutputDebugStringA(buffer);
    }

    // Kept across calls for Shutdown's trailing-reference checks.
    unsigned long s_LastReleaseCount = 0;

    // DALib's own module handle, stored by DllMain and passed to GetModuleFileNameA by Startup.
    HMODULE s_Module = nullptr;

    // The _access mode that tests for read permission.
    constexpr int ACCESS_READ = 4;
} // namespace

// Both start null; the host installs its handlers before DALib::Startup (freelancer.exe does
// it in WinMain).
FatalErrorFnType g_FatalErrorFn = nullptr;
CriticalWarningFnType g_CriticalWarningFn = nullptr;

ICOManager* DALib::g_Dacom = nullptr;
IEngine* DALib::g_Engine = nullptr;
IEngine* DALib::g_Engine2 = nullptr;
IRenderer2* DALib::g_Renderer = nullptr;
IAnimation2* DALib::g_Anim = nullptr;
IHardpoint* DALib::g_Hardpoint = nullptr;
IDeformable* DALib::g_Deform = nullptr;
IChannel* DALib::g_Channel = nullptr;
IRenderPipeline* DALib::g_Pipeline = nullptr;
IRPDraw* DALib::g_RPDraw = nullptr;
IRPIndexBuffer* DALib::g_RPIndexBuffer = nullptr;
IRPVertexBuffer* DALib::g_RPVertexBuffer = nullptr;
IFileSystem* DALib::g_DataFileSystem = nullptr;
ISoundManager* DALib::g_Sound = nullptr;
IStreamer2* DALib::g_Streamer = nullptr;
ITextureLibrary2* DALib::g_TextureLib = nullptr;
IMaterialLibrary* DALib::g_MaterialLib = nullptr;
IMaterialBatcher2* DALib::g_MaterialBatcher = nullptr;
IVertexBufferManager* DALib::g_VertexBuffer = nullptr;
IAlchemy* DALib::g_Alchemy = nullptr;
IFxRuntime* DALib::g_FxRuntime = nullptr;
IFxEffectLibrary* DALib::g_FxEffectLibrary = nullptr;
IMatAnimLibrary* DALib::g_MatAnimLibrary = nullptr;
IVMeshLibrary* DALib::g_VMeshLibrary = nullptr;

// Helpers local to this file.
namespace
{
    // One release block of DALib's teardown. The count is stored even when 0.
    template <typename T>
    void ReleaseGlobal(T*& global)
    {
        if (global != nullptr)
        {
            s_LastReleaseCount = reinterpret_cast<IDAComponent*>(global)->Release();
            global = nullptr;
        }
    }
} // namespace

// Helpers local to this file.
namespace
{
    // Reads iniPath, else DACOM.INI in the cwd if readable, else DACOM.INI next to DALib.dll.
    Genresult LoadINIConfig(const char* iniPath)
    {
        if (iniPath != nullptr)
            return DALib::g_Dacom->SetINIConfig(iniPath, 0);
        if (_access("DACOM.INI", ACCESS_READ) == 0)
            return DALib::g_Dacom->SetINIConfig("DACOM.INI", 0);

        char modulePath[MAX_PATH];
        char drive[0x44];
        char dir[0x100];
        char iniFile[0x100];
        GetModuleFileNameA(s_Module, modulePath, MAX_PATH);
        _splitpath(modulePath, drive, dir, nullptr, nullptr);
        _makepath(iniFile, drive, dir, "DACOM.INI", nullptr);
        return DALib::g_Dacom->SetINIConfig(iniFile, 0);
    }

    // Null when a step fails. The SystemContainer instance is released only once ISystemContainer
    // was obtained from it; it leaks on every earlier failure.
    ISystemContainer* CreateSystemContainer()
    {
        AggregatedComponentDesc desc = {sizeof(AggregatedComponentDesc), "SystemContainer", nullptr, nullptr,
                                        nullptr};
        IDAComponent* system = nullptr;
        if (DALib::g_Dacom->CreateInstance(&desc, (void**)(&system)) != GR_OK)
            return nullptr;
        IAggregateComponent* aggregate = nullptr;
        if (system->QueryInterface(IID_IAggregateComponent, (void**)(&aggregate)) != GR_OK)
            return nullptr;
        const Genresult initResult = aggregate->Initialize();
        aggregate->Release();
        ISystemContainer* container = nullptr;
        if (initResult == GR_OK &&
            system->QueryInterface(IID_ISystemContainer, (void**)(&container)) == GR_OK)
            system->Release();
        return container;
    }

    // Starts the sound manager and the streamer. False when one of them fails to start.
    bool StartSoundDevices(HWND hwnd)
    {
        // A sound device that fails to start is shut down and dropped.
        bool started = true;
        if (DALib::g_Sound != nullptr && DALib::g_Sound->StartupDevice(hwnd, SOUND_FLAG_HW2D | SOUND_FLAG_HW3D | SOUND_FLAG_RIGHT_HANDED | SOUND_FLAG_ALG_LIGHT) != GR_OK)
        {
            started = false;
            DALib::g_Sound->ShutdownDevice();
            ReleaseGlobal(DALib::g_Sound);
        }

        // The DirectSound reference is released last, and its count too lands in
        // s_LastReleaseCount.
        if (DALib::g_Streamer != nullptr)
        {
            IDirectSound* directSound = nullptr;
            if (DALib::g_Sound != nullptr)
                DALib::g_Sound->GetDirectSound(&directSound);

            StreamerInitDesc desc = {};
            desc.Size = sizeof(StreamerInitDesc);
            desc.DirectSound = directSound;
            desc.Window = hwnd;
            if (DALib::g_Streamer->InitializeDevice(&desc) == 0)
            {
                started = false;
                ReleaseGlobal(DALib::g_Streamer);
            }
            if (directSound != nullptr)
                s_LastReleaseCount = directSound->Release();
        }
        return started;
    }
} // namespace

// Load the system interfaces before the engine. A missing container still allows
// engine creation, and the host decides whether to continue after an audio failure.
// Retail: 0x065c1160
bool __cdecl DALib::Startup(HWND hwnd, const char* iniPath)
{
    g_Dacom = DACOM_Acquire();
    if (g_Dacom == nullptr)
    {
        DebugPrint("ERROR: creating DACOM with INI file\n");
        return false;
    }

    if (LoadINIConfig(iniPath) != GR_OK)
    {
        DebugPrint("ERROR: creating DACOM with INI file\n");
        return false;
    }

    bool result = true;
    ISystemContainer* const container = CreateSystemContainer();

    if (container != nullptr)
    {
        container->LoadSystemComponents();
        container->QueryInterface(IID_ISoundManager, (void**)(&g_Sound));
        container->QueryInterface(IID_IStreamer2, (void**)(&g_Streamer));
        container->QueryInterface(IID_IRenderPipeline8B, (void**)(&g_Pipeline));
        if (g_Pipeline != nullptr)
        {
            g_Pipeline->QueryInterface(IID_IRPDraw, (void**)(&g_RPDraw));
            g_Pipeline->QueryInterface(IID_IRPIndexBuffer, (void**)(&g_RPIndexBuffer));
            g_Pipeline->QueryInterface(IID_IRPVertexBuffer, (void**)(&g_RPVertexBuffer));
        }
        container->QueryInterface(IID_ITextureLibrary2, (void**)(&g_TextureLib));
        container->QueryInterface(IID_IMaterialLibrary, (void**)(&g_MaterialLib));
        container->QueryInterface(IID_IMaterialBatcher2, (void**)(&g_MaterialBatcher));
        container->QueryInterface(IID_IVertexBufferManager, (void**)(&g_VertexBuffer));
        container->QueryInterface(IID_IAlchemy, (void**)(&g_Alchemy));
        container->QueryInterface(IID_IFxRuntime, (void**)(&g_FxRuntime));
        container->QueryInterface(IID_IMatAnimLibrary, (void**)(&g_MatAnimLibrary));
        container->QueryInterface(IID_IVMeshLibrary, (void**)(&g_VMeshLibrary));

        if (!StartSoundDevices(hwnd))
            result = g_CriticalWarningFn(CRITICAL_WARNING_SOUND_INIT_FAILED, nullptr);
    }

    // container is NULL here when the SystemContainer failed.
    {
        AggregatedComponentDesc desc = {sizeof(ComponentDesc), "Engine", nullptr, nullptr, nullptr};
        if (g_Dacom->CreateInstance(&desc, (void**)(&g_Engine)) ==
            GR_OK)
        {
            g_Engine->LoadEngineComponents(container);
            g_Engine->QueryInterface(IID_IAnimation2, (void**)(&g_Anim));
            g_Engine->QueryInterface(IID_IRenderer2, (void**)(&g_Renderer));
            g_Engine->QueryInterface(IID_IHardpoint, (void**)(&g_Hardpoint));
            g_Engine->QueryInterface(IID_IDeformable, (void**)(&g_Deform));
            g_Engine->QueryInterface(IID_IChannel, (void**)(&g_Channel));
            g_Engine->QueryInterface(IID_IEngine2, (void**)(&g_Engine2));
        }
    }

    // No g_Alchemy check -- a NULL g_Alchemy is passed through.
    {
        AggregatedComponentDesc desc = {sizeof(ComponentDesc), "FxEffectLibrary", nullptr, nullptr, nullptr};
        if (g_Dacom->CreateInstance(&desc,
                                  (void**)(&g_FxEffectLibrary)) == GR_OK)
        {
            g_FxEffectLibrary->BindAlchemy(g_Alchemy, g_Alchemy);
        }
    }

    if (container != nullptr)
        container->Release();

    return result;
}

// A "FileSystem" descriptor with the "DOS" implementation; the result is written straight into
// DALib::g_DataFileSystem; neither g_Dacom nor the result is checked.
// Retail: 0x065c1610
void __cdecl DALib::OpenData(const char* dataPath)
{
    FileSystemDesc desc;
    desc.Init(dataPath, "FileSystem");
    desc.Implementation = "DOS";
    g_Dacom->CreateInstance(&desc, (void**)(&g_DataFileSystem));
}

// Retail: 0x065c1690
void __cdecl DALib::CloseData()
{
    ReleaseGlobal(g_DataFileSystem);
}

// DALib::g_DataFileSystem is not touched (CloseData is the host's job); g_MatAnimLibrary and
// g_VMeshLibrary are neither released nor cleared.
// Retail: 0x065c16b0
void __cdecl DALib::Shutdown(HWND /*hwnd*/)
{
    OutputDebugStringA("DALib::Shutdown () ENTER\n");

    if (g_FxEffectLibrary != nullptr)
        g_FxEffectLibrary->ClearEffects();
    IRenderPipeline* const savedPipeline = g_Pipeline;
    ReleaseGlobal(g_FxEffectLibrary);
    ReleaseGlobal(g_Channel);
    ReleaseGlobal(g_Anim);
    ReleaseGlobal(g_Renderer);
    ReleaseGlobal(g_Hardpoint);
    ReleaseGlobal(g_Deform);
    ReleaseGlobal(g_Engine2);
    ReleaseGlobal(g_Engine);

    if (s_LastReleaseCount != 0)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", __FILE__, __LINE__, "DA ENGINE: trailing references");
    }

    ReleaseGlobal(g_TextureLib);
    ReleaseGlobal(g_MaterialBatcher);
    ReleaseGlobal(g_MaterialLib);

    if (g_Alchemy != nullptr)
    {
        g_Alchemy->ClearNodeLibrary();
        g_Alchemy->ReleaseVertexBuffer();
        ReleaseGlobal(g_Alchemy);
    }

    ReleaseGlobal(g_FxRuntime);

    if (g_VertexBuffer != nullptr)
    {
        g_VertexBuffer->VBMgrReleaseAll();
        ReleaseGlobal(g_VertexBuffer);
    }

    ReleaseGlobal(g_Streamer);

    if (g_Sound != nullptr)
    {
        g_Sound->ShutdownDevice();
        ReleaseGlobal(g_Sound);
    }

    ReleaseGlobal(g_RPDraw);
    ReleaseGlobal(g_RPIndexBuffer);
    ReleaseGlobal(g_RPVertexBuffer);

    if (g_Pipeline != nullptr)
    {
        g_Pipeline->ShutdownPipeline();
        ReleaseGlobal(g_Pipeline);
    }

    // The pipeline pointer saved before teardown is released until a Release returns 0.
    while (s_LastReleaseCount != 0)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", __FILE__, __LINE__, "******* DA SYSTEM: trailing references *******");
        s_LastReleaseCount = savedPipeline->Release();
    }

    if (g_Dacom != nullptr)
    {
        g_Dacom->Shutdown();
        g_Dacom = nullptr;
    }

    OutputDebugStringA("DALib::Shutdown () EXIT\n");
}

// Retail: 0x065c5d40
BOOL WINAPI DllMain(HMODULE module, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        s_Module = module;
        DisableThreadLibraryCalls(module);
    }
    return TRUE;
}
