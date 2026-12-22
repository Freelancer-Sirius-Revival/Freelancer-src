// GFScript, GFMirrorDatabase, functions that search a loaded script, and GFLoadScriptEngine.
// Script.h declares them; ScriptSpawn.cpp creates the objects of a script.
//
// Retail: freelancer.exe, Client\Gf\Script.cpp and Client\Gf\MirrorDatabase.h.

#include "Script.h"

#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "GameFlow/CharacterInfoDB.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Server/Pub.h"
#include "DACOM/DACOM.h"
#include "Common/Graphics/FadeToBlack.h"
#include "GameFlow/GF.h"
#include "GameFlow/CharacterObject.h"
#include "ThornCamera.h"
#include "ScriptLight.h"
#include "ThornScene.h"
#include "ThornComponent.h"
#include "ScriptSound.h"
#include "Common/Mouse.h"
#include "NeuroNet/Missions/KnowledgeMap.h"
#include "Network/LoginMgr.h"
#include "NeuroNet/NavMap/NNNavMap.h"
#include "NeuroNet/Dialogs/NNOfferDialog.h"
#include "Interface/WinFactory.h"
#include "Common/Audio/ClientSoundArch.h"
#include "GameFlow/LocationController.h"
#include "NeuroNet/NNArrivalText.h"
#include "GameFlow/ObjectProp.h"
#include "Space/PlayerSpawn.h"
#include "GameFlow/RoomCamera.h"
#include "GameFlow/RoomControl.h"
#include "Common/Audio/ISound.h"
#include "Common/Audio/SoundConfig.h"
#include "SoundManager/SoundManager.h"
#include "Space/Letterbox.h"
#include "Thorn/Thorn.h"
#include "Decomp/TextOrEmpty.h"

#include <math.h>
#include <string.h>

namespace
{
    constexpr int SCRIPT_END_EXTRA_TICK_MS = 100;
} // namespace

// SetRoom and Start set the three members.
// Retail: 0x0044eab0
GFScript::GFScript()
    : m_Sequence(nullptr),
      m_PropsToRoom(false),
      m_SoundsUseFade(false)
{
    Init();
}

// Retail: 0x0044eb20
GFScript::~GFScript()
{
    for (CThornComponent* const object : m_Spawned)
        delete object;
    m_SoundEvents.clear();
}

// Retail: 0x0044ebf0
void GFScript::Init()
{
    m_Frame.SetIdentity();
    m_Room = nullptr;
    m_Mirror = nullptr;
    m_Engine = nullptr;
    m_Duration = 0;
    m_SkipToEnd = false;
    m_TornDown = false;
    m_Finished = false;
    m_PlayerActor = false;
    m_PlayerCharacter = nullptr;
    m_PlayerCsys.SetIdentity();
    m_PlayerFloorHeight = 0.0f;
    m_PlayerDeformInstance = nullptr;
    m_BindMode = SCRIPT_BIND_SEQUENCE;
    m_Loop = false;
    m_OwnScript = false;
    m_ApplySpatial = true;
    m_Priority = 0;
    m_Fade = false;
    m_FadeStarted = false;
    m_Name = nullptr;
    m_ScriptFile = nullptr;
}

// Retail: 0x0044ece0
void GFScript::SetRoom(CRoomRuntime* room, GFScriptSequence* sequence)
{
    m_Room = room;
    m_Sequence = sequence;
}

// Retail: 0x0044ed00
void GFScript::Teardown()
{
    if (m_TornDown)
        return;
    StopScriptSounds();
    for (int index = 0; index < (int)m_Spawned.size(); ++index)
    {
        CThornComponent* const object = m_Spawned[index];
        if (object == nullptr)
            continue;
        object->SetScene(nullptr);
        object->Stop();
        m_Engine->DetachEntity(index);
    }
    m_Engine = nullptr;
    m_Sequence->ClearProps();
    m_Mirror = nullptr;
    MallocStrfree(&m_Name);
    MallocStrfree(&m_ScriptFile);
    m_TornDown = true;
}

// Can write a part of out even when it returns false.
// Retail: 0x0044f270
bool GFScript::CollectSoundEvent(int eventID, GFScriptSoundEvent* out)
{
    if (m_Engine == nullptr)
        return false;
    ThornEventDesc const* const event = m_Engine->GetEventByID(eventID);
    if (event->Type != THORN_TYPE_START_SOUND)
        return false;
    out->StartMs = event->StartMs;
    out->EndMs = event->StartMs + event->DurationMs;
    out->Loop = (event->Flags & THORN_FLAG_SOUND_LOOP) != 0;
    int const entityIndex = event->PrimaryIndex;
    ThornEntitySnap const* const snap = m_Engine->GetEntityDesc(entityIndex);
    if (snap->Type != THORN_ENTITY_SOUND)
        return false;
    if ((snap->Flags & THORN_ENTITY_FLAG_REFERENCE) != 0)
        return false;
    out->Spatial = (snap->Flags & THORN_ENTITY_FLAG_SOUND_SPATIAL) != 0;
    if (_stricmp(snap->TemplateName, "PlayerShipSound") == 0)
        return false;
    CThornComponent* const object = m_Spawned[entityIndex];
    if (object == nullptr)
        return false;
    CThornSound* const sound = static_cast<CThornSound*>(object);
    out->Arch = sound->GetArch();
    out->Sound = sound;
    return true;
}

// Retail: 0x0044f310
void GFScript::CollectSoundEvents()
{
    if (m_Engine == nullptr)
        return;
    int const count = (int)m_Engine->GetEventCount();
    for (int index = 0; index < count; ++index)
    {
        ThornEventDesc const* const event = m_Engine->GetEventByIndex(index);
        GFScriptSoundEvent local;
        memset(&local, 0, sizeof(local));
        if (!CollectSoundEvent(event->UniqueID, &local))
            continue;
        local.EventID = event->UniqueID;
        local.Handle = nullptr;
        local.Started = false;
        m_SoundEvents.push_back(local);
    }
}

// Retail: 0x0044f410
void GFScript::StartScriptSounds()
{
    for (GFScriptSoundEvent& node : m_SoundEvents)
    {
        if (node.Started)
            continue;
        Archetype::ISound* const arch = node.Arch;
        if (arch != nullptr)
        {
            if (!arch->IsStreamer())
            {
                arch->Acquire();
            }
            else
            {
                SoundPlayKey key = {};
                key.Flags = MakeSoundKeyFlags(arch->IsStreamer(), node.Spatial, node.Loop);
                ISoundSource* handle = nullptr;
                PlayClientSoundArch(arch, &key, &handle, true);
                node.Handle = handle;
            }
        }
        node.Started = true;
    }
}

// Retail: 0x0044f500
int GFScript::GetSoundTailMs()
{
    int tail = 0;
    int const clock = m_Engine->GetClockMs();
    for (GFScriptSoundEvent& event : m_SoundEvents)
    {
        if (event.Sound == nullptr)
            continue;
        if (!event.Sound->IsHoldingScript())
            continue;
        int const remaining = event.EndMs - clock;
        if (remaining > tail)
            tail = remaining;
    }
    return tail;
}

// Retail: 0x0044f550
void GFScript::StopScriptSounds()
{
    for (GFScriptSoundEvent& node : m_SoundEvents)
    {
        if (!node.Started)
            continue;
        Archetype::ISound* const arch = node.Arch;
        if (arch != nullptr)
        {
            if (!arch->IsStreamer())
            {
                arch->Release();
            }
            else if (node.Handle != nullptr)
            {
                ISoundSource* const handle = node.Handle;
                handle->Stop();
                handle->Release();
                node.Handle = nullptr;
            }
        }
        node.Started = false;
    }
}

// Retail: 0x0044f5c0
void GFScript::RemoveSoundEvent(ISoundSource* handle)
{
    if (handle == nullptr)
        return;
    std::list<GFScriptSoundEvent>::iterator it = m_SoundEvents.begin();
    for (; it != m_SoundEvents.end(); ++it)
    {
        if (it->Handle == handle)
        {
            m_SoundEvents.erase(it);
            return;
        }
    }
}

// The new source is not stored in the event.
// Retail: 0x0044f610
ISoundSource* GFScript::PlayStreamedSoundEvent(int eventID, int offset)
{
    ISoundSource* result = nullptr;
    for (GFScriptSoundEvent& event : m_SoundEvents)
    {
        if (event.EventID != eventID)
            continue;
        if (event.Handle == nullptr)
            break;

        ISoundSource* const handle = event.Handle;
        RestartClientStreamedSound(handle, event.Arch, offset);
        event.Started = false;
        return handle;
    }

    GFScriptSoundEvent local;
    memset(&local, 0, sizeof(local));
    if (!CollectSoundEvent(eventID, &local))
        return result;

    Archetype::ISound* const arch = local.Arch;
    SoundPlayKey key = {};
    key.Flags = MakeSoundKeyFlags(arch->IsStreamer(), local.Spatial, local.Loop);
    key.Offset = (unsigned)offset;
    PlayClientSoundArch(arch, &key, &result, false);
    return result;
}

// Retail: 0x0044f720
void GFScript::Start(IScriptEngine* engine, char const* scriptFile, ScriptBindMode bindMode,
                      bool loop, bool ownScript,
                      bool applySpatial, int priority, bool fade,
                      char const* name, bool propsToRoom,
                      bool soundsUseFade)
{
    m_Engine = engine;
    m_BindMode = bindMode;
    m_OwnScript = ownScript;
    m_ApplySpatial = applySpatial;
    m_Loop = loop;
    m_PropsToRoom = propsToRoom;
    m_Fade = fade;
    m_Priority = priority;
    m_FadeStarted = false;
    m_SoundsUseFade = soundsUseFade;
    MallocStrcpy(&m_Name, name);
    MallocStrfree(&m_ScriptFile);
    MallocStrcpy(&m_ScriptFile, scriptFile);
    if (m_Engine == nullptr)
        return;
    m_Duration = m_Engine->GetScriptDuration();
    Spawn();
    CollectSoundEvents();
    StartScriptSounds();
    m_Engine->SetLooping(m_Loop);
    m_Engine->StartPlayback(0);
    m_Engine->TickPlayback(0);
}

// After the end the engine gets SCRIPT_END_EXTRA_TICK_MS more.
// Retail: 0x0044f7f0
bool GFScript::Update(int ms)
{
    if (m_Engine == nullptr)
    {
        m_Finished = true;
        return m_Finished;
    }
    if (!m_Finished)
    {
        if (!m_SkipToEnd)
        {
            m_Engine->TickPlayback(GetSoundTailMs() + ms);
            int const clock = m_Engine->GetClockMs();
            if (!m_Loop && (unsigned)clock >= (unsigned)m_Duration)
                m_Finished = true;
            if (m_Fade && !m_FadeStarted)
            {
                unsigned const remainingMs =
                    (unsigned)m_Duration - (unsigned)clock;
                double const secondsExact = remainingMs * 0.001;
                float const seconds = (float)secondsExact;
                if (secondsExact <= GetFadeDuration())
                {
                    if (seconds > 0.0f)
                        SetFadeTarget(FADE_LEVEL_COVERED, 1.0f / seconds);
                    else
                        SetFadeImmediate(FADE_LEVEL_COVERED);
                    m_FadeStarted = true;
                }
            }
        }
        else
        {
            m_Engine->TickPlayback(m_Duration - m_Engine->GetClockMs());
            if (m_Fade)
            {
                SetFadeImmediate(FADE_LEVEL_COVERED);
                m_FadeStarted = true;
            }
            m_Finished = true;
            m_SkipToEnd = false;
        }
    }
    if (!m_Finished)
        return m_Finished;

    m_Engine->TickPlayback(SCRIPT_END_EXTRA_TICK_MS);
    if (m_Fade)
    {
        SetFadeImmediate(FADE_LEVEL_COVERED);
        m_FadeStarted = true;
    }
    return m_Finished;
}

// Retail: 0x0044f950
void GFScript::Restart()
{
    if (m_Engine == nullptr)
        return;
    m_Engine->StopPlayback();
    m_Engine->StartPlayback(0);
}

// Retail: 0x0044f970
void GFScript::DrawEffects(ICamera* camera)
{
    for (CThornComponent* const object : m_Spawned)
    {
        if (object != nullptr)
            object->DrawEffects(camera);
    }
}

// The entity must have an object.
// Retail: 0x0044f9a0
void GFScript::SetEntityPropDetached(int index, bool detached)
{
    InstanceIndex instance = m_Spawned[index]->GetEngineInstance();
    m_Sequence->SetPropDetached(instance, detached);
}

// Retail: 0x0044f9d0
void GFScript::SkipToEnd()
{
    m_SkipToEnd = true;
}

// Retail: 0x0044f9e0
void GFScript::Advance(float scale)
{
    unsigned const remainingMs =
        (unsigned)m_Duration - (unsigned)m_Engine->GetClockMs();
    if (remainingMs == 0)
        return;
    int ms = (int)floor((double)remainingMs * scale + 0.5);
    if (scale >= 1.0f)
        ++ms;
    Update(ms);
}

// Retail: 0x0044fa60
InstanceIndex GFEngineInstanceAncestor(InstanceIndex instance, int levels)
{
    InstanceIndex current = instance;
    if (levels <= 0)
        return current;

    int remaining = levels;
    do
    {
        current = DALib::g_Engine->GetInstanceParent(current);
        --remaining;
    } while (remaining != 0);
    return current;
}

// Retail: 0x0044fa90
void GFScriptCharacterAnimations(IScriptEngine* script, bool acquire)
{
    if (script == nullptr)
        return;
    int const count = (int)script->GetEventCount();
    for (int index = 0; index < count; ++index)
    {
        ThornMotionEventDesc const* const desc =
            static_cast<ThornMotionEventDesc const*>(script->GetEventByIndex(index));
        if (desc->Type != THORN_TYPE_START_MOTION)
            continue;
        if (acquire)
            GetCharacterInfoDB()->QueueScript(desc->Animation);
        else
            GetCharacterInfoDB()->ReleaseScriptByName(desc->Animation);
    }
}

// Retail: 0x0044faf0
void GFScriptFindBackgroundAudio(IScriptEngine* script, bool* outAmbient,
                                 bool* outMusic)
{
    if (outAmbient != nullptr)
        *outAmbient = false;
    if (outMusic != nullptr)
        *outMusic = false;
    if (script == nullptr)
        return;
    int const count = (int)script->GetEntityCount();
    for (int index = 0; index < count; ++index)
    {
        ThornEntitySnap const* const entity = script->GetEntityDesc(index);
        if (entity->Type != THORN_ENTITY_SOUND)
            continue;
        bool* out = nullptr;
        if (_stricmp(entity->TemplateName, "BackgroundAmbient") == 0)
            out = outAmbient;
        else if (_stricmp(entity->TemplateName, "BackgroundMusic") == 0)
            out = outMusic;
        else
            continue;
        if (out != nullptr)
            *out = true;
    }
}

// Retail: 0x004539b0
GFMirrorDatabase::GFMirrorDatabase()
{
}

// Retail: 0x004539e0
GFMirrorDatabase::~GFMirrorDatabase()
{
    Entries.clear();
}

// Retail: 0x00453a40
void GFMirrorDatabase::Add(CCharacterObject* object, char const* objName)
{
    Entry entry;
    entry.Object = object;
    entry.Name = TextOrEmpty(objName);
    Entries.push_back(entry);
}

// Retail: 0x00453b50
CCharacterObject* GFMirrorDatabase::First() const
{
    if (Entries.empty())
        return nullptr;
    return Entries.front().Object;
}

// Retail: 0x00453b60
CCharacterObject* GFMirrorDatabase::Find(char const* objName) const
{
    for (Entry const& entry : Entries)
    {
        if (_stricmp(entry.Name.c_str(), objName) == 0)
            return entry.Object;
    }
    return nullptr;
}

namespace
{
    bool IsScriptPathSeparator(char value)
    {
        return value == '\\' || value == '/';
    }

    // Whether ReadFile finds path outside the data folder. ReadFile uses a path with a leading
    // separator or a drive letter as it is, drops one leading ".\", and lets every leading ".."
    // remove a folder of the root; Windows resolves the other "." and ".." when it opens the file.
    bool ScriptPathLeavesDataFolder(char const* path)
    {
        // A root, a drive, a UNC path or an NTFS stream.
        if (IsScriptPathSeparator(path[0]) || strchr(path, ':') != nullptr)
            return true;

        char const* rest = path;
        if (rest[0] == '.' && IsScriptPathSeparator(rest[1]))
            rest += 2;
        if (rest[0] == '.' && rest[1] == '.')
            return true;

        // A ".." that climbs above the data folder.
        int depth = 0;
        char const* component = path;
        for (;;)
        {
            // In a double-byte code page a trail byte can be 0x5c and is then no separator.
            char const* end = component;
            while (*end != '\0' && !IsScriptPathSeparator(*end))
            {
                if (IsDBCSLeadByte((BYTE)(*end)) && end[1] != '\0')
                    ++end;
                ++end;
            }
            size_t const length = (size_t)(end - component);
            if (length == 2 && component[0] == '.' && component[1] == '.')
            {
                --depth;
                if (depth < 0)
                    return true;
            }
            else if (length != 0 && !(length == 1 && component[0] == '.'))
            {
                ++depth;
            }
            if (*end == '\0')
                return false;
            component = end + 1;
        }
    }
} // namespace

IScriptEngine* GFLoadScriptEngine(char const* path)
{
    if (path != nullptr && path[0] != '\0')
    {
        if (ScriptPathLeavesDataFolder(path))
        {
            g_Fdump(FDUMP_ERROR, "*** ERROR: Cannot load script file %s (outside the data folder)\n",
                  path);
            return nullptr;
        }
    }
    return ThornScriptLoad(path);
}
