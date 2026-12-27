// The current system on the client: entering and leaving it, its file, its background, its music
// and the update of everything around the ships.
//
// Retail: freelancer.exe, Client\space\StarSys.cpp (with the StarSphere.h background object).

#include "StarSys.h"

#include "CliAsteroid.h"
#include "Common/Constants.h"
#include "NebulaEffect.h"
#include "Common/CliArch.h"
#include "Space/Objects/ClientShipGameobj.h"
#include "Common/Graphics/MeshHolder.h"
#include "Space/Objects/ClientObjDB.h"
#include "Common/Graphics/GameLight.h"
#include "Common/Graphics/LightGrid.h"
#include "Core/GameOptions.h"
#include "Core/FrameTimer.h"
#include "Common/Audio/ClientSoundArch.h"
#include "Space/PlayerBehavior.h"
#include "Space/PlayerSpawn.h"
#include "SpaceDust.h"
#include "Space/SceneObjDraw.h"
#include "SolarWorld.h"
#include "Space/Cameras/SpaceCamera.h"
#include "StarSphere.h"
#include "PlanetRing.h"
#include "Common/Graphics/ShapeDB.h"
#include "Space/Effects/TradeLaneRingRuntime.h"
#include "Common/Audio/Voice.h"

#include "DALib/DALib.h"
#include "Common/AsteroidSystem.h"
#include "Common/Equip.h"
#include "Common/Object.h"
#include "Common/FLIDMaker.h"
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/PhySys.h"
#include "IVP/ivp_real_object.h"
#include "Common/Universe.h"
#include "DACOM/DACOM.h"
#include "DACOM/IIDs.h"
#include "EngBase/EngBase.h"
#include "Render/IFLAppearance.h"
#include "SoundManager/SoundManager.h"

#include <cstring>
#include <list>

namespace
{
    // SetClientBackgroundMusic then takes music_fade_time.
    constexpr float MUSIC_DEFAULT_FADE = -1.0f;
    // Seconds between two searches for hostile ships. MUSIC_DANGER_SCAN_NOW in the timer starts a
    // search in the next update.
    constexpr float MUSIC_DANGER_SCAN_SECONDS = 2.0f;
    constexpr float MUSIC_DANGER_SCAN_NOW = 1000.0f;

    // The background detail from which the sky shows complex stars, basic stars or only nebulae.
    constexpr float STAR_SPHERE_COMPLEX_STARS_DETAIL = 0.75f;
    constexpr float STAR_SPHERE_BASIC_STARS_DETAIL = 0.5f;
    constexpr float STAR_SPHERE_NEBULAE_DETAIL = 0.001f;

    // An attitude up to the first is hostile, from the second on friendly.
    constexpr float ATTITUDE_HOSTILE_LIMIT = -0.6f;
    constexpr float ATTITUDE_FRIENDLY_LIMIT = 0.6f;
} // namespace

namespace
{
    // [Archetype] voice
    struct StarSysVoiceLine
    {
        VoiceProfileID VoiceID;
        VoiceLineID MsgID;
    };

    // Archetypes of the last system, kept until the new one is loaded.
    std::list<Archetype::CRootArchetype*> s_KeepAliveRoots;
    // [Archetype] voice
    std::list<StarSysVoiceLine> s_PreloadVoices;
    // [Archetype] snd
    std::list<unsigned> s_PreloadSounds;
    // [Archetype]
    std::list<Archetype::CRootArchetype*> s_PreloadArchetypes;
    // [Object] archetype. Released once the file is loaded.
    std::list<Archetype::CRootArchetype*> s_ObjectArchetypes;
    // [TexturePanels]
    ShapeDB s_StarSysShapeDB;
    std::list<CNebulaEffect*> s_Nebulae;

    Universe::ISystem const* s_System = nullptr;

    // What the music follows.
    enum MusicState
    {
        MUSIC_STATE_SPACE = 0,
        MUSIC_STATE_DANGER = 1,
        MUSIC_STATE_BATTLE = 2,
        MUSIC_STATE_OVERRIDE = 3,
        MUSIC_STATE_SILENT = 4
    };

    struct MusicTracks
    {
        unsigned Space = 0;
        unsigned Danger = 0;
        unsigned Battle = 0;
    };

    // Set by a mission.
    struct MusicOverride
    {
        MusicTracks Tracks;       // each in place of the track of the system
        unsigned Track = 0;       // in place of all other music
        float Fade = MUSIC_DEFAULT_FADE;
        bool Loop = true;         // false: the music plays once
    };

    // The background music of a system. StarSysEnter starts with a new one.
    class SystemMusic
    {
    public:
        // [Music]
        void ReadSection(INIReader& reader, char const* path);
        void SetOverride(MusicOverride const& value) { m_Override = value; }
        // The player fights. Counts for the next Update.
        void NoteBattle() { m_BattleHit = true; }
        // Changes the track with a fade.
        void Update(float dt);

    private:
        unsigned SpaceTrack() const;

        MusicTracks m_System;     // [Music]
        MusicOverride m_Override;
        MusicState m_State = MUSIC_STATE_SPACE;
        unsigned m_Track = 0;
        bool m_CrossFading = false;
        float m_CrossFadeTime = 0.0f;
        bool m_BattleHit = false;
        float m_DangerScanTime = MUSIC_DANGER_SCAN_NOW;
        bool m_Danger = false;
    };
    SystemMusic s_Music;

    // Seconds of the client time.
    double s_PlayerCollisionsSuppressedUntil = 0.0;

    // [System] space_color
    unsigned char s_SpaceColor[3] = {0x00, 0x00, 0x40};
    // [Ambient] color. A system without the section keeps the colour of the system before it.
    unsigned char s_AmbientColor[3] = {0, 0, 0};
    // [Background]
    StarSphereBackground s_StarSphereBackground;

    IObjRW* PlayerObjRW()
    {
        return GetPlayerObjRW();
    }

    CObject* PlayerCObject(IObjRW* player)
    {
        return static_cast<IObjInspectImpl*>(player)->GetCObject();
    }

    IObjRW* FindClientObject(WorldObjectID id)
    {
        return ClientObjDB_FindObject(id, ANY_GAMEOBJ_KIND);
    }

    // The class of an archetype of an [Object] section.
    enum PreloadArchKind
    {
        PRELOAD_ARCH_SIMPLE = 0,
        PRELOAD_ARCH_SOLAR = 2,
        PRELOAD_ARCH_ASTEROID = 4
    };
    // fileName: for the message.
    // Retail: 0x00553100
    void PreloadObjectArchetype(char const* name, int kind, char const* fileName)
    {
        // An archetype that does not exist is left out.
        Archetype::CRootArchetype* arch = nullptr;
        if (kind == PRELOAD_ARCH_SIMPLE)
        {
            IDString nick;
            nick.ID = CreateID(name);
            arch = Archetype::GetSimple(Archetype::GetSimpleID(nick));
        }
        else if (kind == PRELOAD_ARCH_SOLAR)
        {
            IDString nick;
            nick.ID = CreateID(name);
            GameArchetypeID const id = Archetype::GetSolarID(nick);
            if (IsSetID(id))
                arch = Archetype::GetSolar(id);
            else
                g_Fdump(FDUMP_ERROR,
                        "%s(%d) : *** ERROR: %s: [Object] archetype = %s names no solar archetype; "
                        "it is not preloaded\n",
                        __FILE__, __LINE__, fileName, name);
        }
        else if (kind == PRELOAD_ARCH_ASTEROID)
        {
            IDString nick;
            nick.ID = CreateID(name);
            GameArchetypeID const id = Archetype::GetAsteroidID(nick);
            if (IsSetID(id))
                arch = Archetype::GetAsteroid(id);
            else
                g_Fdump(FDUMP_ERROR,
                        "%s(%d) : *** ERROR: %s: [Object] archetype = %s names no asteroid "
                        "archetype; it is not preloaded\n",
                        __FILE__, __LINE__, fileName, name);
        }

        if (arch == nullptr)
            return;
        Archetype::CliObjPreloadMaterials(arch->Companion, false);
        arch->AddRef();
        s_ObjectArchetypes.push_back(arch);
    }

    // Holds the message until ReleaseSystemPreloads.
    void PreloadVoiceLine(VoiceProfileID voiceID, VoiceLineID msgID)
    {
        CVoiceProfile* const voice = LookupClientVoice(voiceID);
        if (voice == nullptr)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Voice %s is invalid\n", __FILE__, __LINE__,
                  FormatLogID((unsigned int)voiceID));
            return;
        }
        CVoiceMsg* const msg = voice->FindMessage(msgID);
        if (msg == nullptr)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Voice message %s is invalid for voice %s\n",
                  __FILE__, __LINE__, FormatLogID((unsigned int)msgID), FormatLogID((unsigned int)voiceID));
            return;
        }
        msg->Acquire();
        StarSysVoiceLine line;
        line.VoiceID = voiceID;
        line.MsgID = msgID;
        s_PreloadVoices.push_back(line);
    }

    // All solars of the system file.
    // Retail: 0x005547c0
    void PreloadSystemObjectArchetypes(StarSystemID const* systemID)
    {
        char path[MAX_PATH];
        Universe::GetFilename(path, Universe::GetSystem(*systemID)->GetFile());

        INIReader reader;
        if (!reader.Open(path, false))
            return;

        while (reader.ReadHeader())
        {
            if (!reader.IsHeader("Object"))
                continue;
            while (reader.ReadValue())
            {
                if (reader.IsValue("archetype"))
                    PreloadObjectArchetype(reader.GetValueString(), PRELOAD_ARCH_SOLAR, path);
            }
        }
    }

    // src may be null.
    void CopyTruncated(char* dest, unsigned capacity, char const* src)
    {
        if (src == nullptr)
        {
            dest[0] = '\0';
            return;
        }
        unsigned len = (unsigned)strlen(src);
        if (len >= capacity)
            len = capacity - 1;
        memcpy(dest, src, len);
        dest[len] = '\0';
    }

    unsigned char FloatToByte(float value)
    {
        // A value above 255 wraps around.
        return (unsigned char)(int)value;
    }

    // [Archetype]
    void LoadPreloadSection(INIReader& reader)
    {
        while (reader.ReadValue())
        {
            char const* const value = reader.GetValueString();
            if (reader.IsValue("snd"))
            {
                IDString snd;
                snd.ID = CreateID(value);
                PreloadClientSoundArch(&snd);
                s_PreloadSounds.push_back(CreateID(value));
                continue;
            }
            if (reader.IsValue("voice"))
            {
                VoiceProfileID const voiceID = (VoiceProfileID)CreateNicknameID(reader.GetValueString(0));
                PreloadVoiceLine(voiceID, (VoiceLineID)CreateNicknameID(reader.GetValueString(1)));
                continue;
            }

            IDString nick;
            nick.ID = CreateID(value);
            Archetype::CRootArchetype* arch = nullptr;
            if (reader.IsValue("ship"))
                arch = Archetype::GetShipByName(nick);
            else if (reader.IsValue("equipment"))
                arch = Archetype::GetEquipmentByName(nick);
            else if (reader.IsValue("simple"))
                arch = Archetype::GetSimpleByName(nick);
            else if (reader.IsValue("solar"))
                arch = Archetype::GetSolarByName(nick);
            else if (reader.IsValue("asteroid"))
                arch = Archetype::GetAsteroidByName(nick);
            else
                g_Fdump(FDUMP_WARNING,
                      "%s(%d) : *** WARNING: unknown (or old-style) preload archetype\n"
                      "  (%s)",
                      __FILE__, __LINE__, reader.GetLinePtr());

            if (arch != nullptr)
            {
                arch->Load();
                if (arch->Companion != nullptr)
                    arch->Companion->Load(1);
                s_PreloadArchetypes.push_back(arch);
            }
            else
            {
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Failed to preload archetype\n  %s",
                      __FILE__, __LINE__, reader.GetLinePtr());
            }
        }
    }

    // [Nebula]. path: for the message.
    void LoadNebulaSection(INIReader& reader, char const* path)
    {
        char file[0x100];
        char zone[0x40];
        file[0] = '\0';
        zone[0] = '\0';
        CNebulaEffect* nebula = nullptr;
        while (reader.ReadValue())
        {
            if (reader.IsValue("file"))
            {
                // The last file of the section counts.
                CopyTruncated(file, sizeof(file), reader.GetValueString());
                if (nebula == nullptr)
                    nebula = NebulaCreate();
            }
            else if (reader.IsValue("zone"))
            {
                CopyTruncated(zone, sizeof(zone), reader.GetValueString());
            }
        }
        if (nebula == nullptr)
            return;
        // The nebula needs its zone.
        if (Universe::GetZone(zone) == nullptr)
        {
            g_Fdump(FDUMP_ERROR,
                    "%s(%d) : *** ERROR: %s: [Nebula] file %s names zone %s, which the "
                    "system does not have; the nebula is left out\n",
                    __FILE__, __LINE__, path, file, zone);
            NebulaDestroy(nebula);
            return;
        }
        nebula->Load(file, zone);
        s_Nebulae.push_back(nebula);
    }

    // Retail: 0x00553740
    void StarSysLoadINI(char const* path)
    {
        ClientObjDB_FreeSpatial();
        SpaceResetFarClip();

        bool asteroidsLoaded = false;

        INIReader reader;
        if (!reader.Open(path, false))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: unknown system (%s)\n", __FILE__, __LINE__,
                  path);
            ClientObjDB_RebuildSpatial();
            return;
        }

        while (reader.ReadHeader())
        {
            if (reader.IsHeader("System") || reader.IsHeader("SystemInfo"))
            {
                while (reader.ReadValue())
                {
                    if (reader.IsValue("space_color"))
                    {
                        s_SpaceColor[0] = FloatToByte(reader.GetValueFloat(0));
                        s_SpaceColor[1] = FloatToByte(reader.GetValueFloat(1));
                        s_SpaceColor[2] = FloatToByte(reader.GetValueFloat(2));
                    }
                    else if (reader.IsValue("space_farclip"))
                    {
                        SpaceSetFarClip(reader.GetValueFloat(0));
                    }
                }
            }
            else if (reader.IsHeader("Music"))
            {
                s_Music.ReadSection(reader, path);
            }
            else if (reader.IsHeader("Archetype"))
            {
                LoadPreloadSection(reader);
            }
            else if (reader.IsHeader("Ambient"))
            {
                while (reader.ReadValue())
                {
                    if (reader.IsValue("color"))
                    {
                        s_AmbientColor[0] = FloatToByte(reader.GetValueFloat(0));
                        s_AmbientColor[1] = FloatToByte(reader.GetValueFloat(1));
                        s_AmbientColor[2] = FloatToByte(reader.GetValueFloat(2));
                    }
                }
            }
            else if (reader.IsHeader("Background"))
            {
                StarSphereBackground& bg = s_StarSphereBackground;
                bg.Layers[STAR_SPHERE_LAYER_BASIC_STARS].Name.Value = StringAlloc("", false);
                bg.Layers[STAR_SPHERE_LAYER_COMPLEX_STARS].Name.Value = StringAlloc("", false);
                bg.Layers[STAR_SPHERE_LAYER_NEBULAE].Name.Value = StringAlloc("", false);
                while (reader.ReadValue())
                {
                    if (reader.IsValue("basic_stars"))
                        bg.Layers[STAR_SPHERE_LAYER_BASIC_STARS].Name.Value = StringAlloc(reader.GetValueString(), false);
                    else if (reader.IsValue("complex_stars"))
                        bg.Layers[STAR_SPHERE_LAYER_COMPLEX_STARS].Name.Value = StringAlloc(reader.GetValueString(), false);
                    else if (reader.IsValue("nebulae"))
                        bg.Layers[STAR_SPHERE_LAYER_NEBULAE].Name.Value = StringAlloc(reader.GetValueString(), false);
                    else if (reader.IsValue("file"))
                        bg.Layers[STAR_SPHERE_LAYER_COMPLEX_STARS].Name.Value = StringAlloc(reader.GetValueString(), false);
                }
            }
            else if (reader.IsHeader("Dust"))
            {
                CacheString dust;
                dust.Clear();
                while (reader.ReadValue())
                {
                    if (reader.IsValue("spacedust"))
                        dust.Value = StringAlloc(reader.GetValueString(), false);
                }
                SpaceDustSetSystemDust(&dust);
            }
            else if (reader.IsHeader("LightSource"))
            {
                CGameLight* const light = new CGameLight;
                if (light == nullptr)
                {
                    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__,
                          "no memory for a [LightSource]; the light is left out");
                    continue;
                }
                light->Load(&reader);
                light->Release();
            }
            else if (reader.IsHeader("Object"))
            {
                SpawnWorldSolarFromObjectSection(reader);
            }
            else if (reader.IsHeader("TexturePanels"))
            {
                while (reader.ReadValue())
                {
                    if (reader.IsValue("file"))
                        s_StarSysShapeDB.Load(GetFullFilename(reader.GetValueString()), nullptr);
                }
            }
            else if (reader.IsHeader("Asteroids"))
            {
                if (!asteroidsLoaded)
                {
                    CmnAsteroid::Load(s_System != nullptr ? s_System->GetID() : NO_SYSTEM_ID);
                    asteroidsLoaded = true;
                }
                char file[0x100];
                char zone[0x40];
                file[0] = '\0';
                zone[0] = '\0';
                while (reader.ReadValue())
                {
                    if (reader.IsValue("file"))
                        CopyTruncated(file, sizeof(file), reader.GetValueString());
                    else if (reader.IsValue("zone"))
                        CopyTruncated(zone, sizeof(zone), reader.GetValueString());
                }
                CliAsteroidCreateAndLoad(file, zone);
            }
            else if (reader.IsHeader("Nebula"))
            {
                LoadNebulaSection(reader, path);
            }
        }
        reader.Close();
        ClientObjDB_RebuildSpatial();
    }

    // The preloads of [Archetype].
    // Retail: 0x00554ce0
    void ReleaseSystemPreloads()
    {
        for (Archetype::CRootArchetype* const archetype : s_PreloadArchetypes)
            archetype->Release();
        s_PreloadArchetypes.clear();

        for (unsigned const soundID : s_PreloadSounds)
        {
            IDString snd;
            snd.ID = soundID;
            UnloadClientSoundArch(&snd);
        }
        s_PreloadSounds.clear();

        for (StarSysVoiceLine const& line : s_PreloadVoices)
        {
            CVoiceProfile* const voice = LookupClientVoice(line.VoiceID);
            if (voice == nullptr)
            {
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Voice %s is invalid\n", __FILE__, __LINE__,
                      FormatLogID((unsigned int)line.VoiceID));
                continue;
            }
            CVoiceMsg* const msg = voice->FindMessage(line.MsgID);
            if (msg != nullptr)
                msg->Release();
            else
                g_Fdump(FDUMP_WARNING,
                      "%s(%d) : *** WARNING: Voice message %s is invalid for voice %s\n",
                      __FILE__, __LINE__, FormatLogID((unsigned int)line.MsgID),
                      FormatLogID((unsigned int)line.VoiceID));
        }
        s_PreloadVoices.clear();
    }

    // Archetypes that both systems use stay loaded.
    struct CKeepLoadedRoots : Archetype::CArchEnumeratorArchetype
    {
        // Retail: 0x00554e20
        bool Enumerate(Archetype::CRootArchetype* record) override
        {
            if (record->LoadCount > 0)
            {
                record->AddRef();
                s_KeepAliveRoots.push_back(record);
            }
            return true;
        }
    };

    // In multiplayer the objects of the local player do not collide until
    // s_PlayerCollisionsSuppressedUntil.
    // Retail: 0x005544e0
    IVP_BOOL __cdecl StarSysCollisionFilter(IVP_Real_Object* a, IVP_Real_Object* b)
    {
        if (SinglePlayer())
            return IVP_TRUE;
        if (a == nullptr || b == nullptr)
            return IVP_TRUE;

        CObject* objA = static_cast<CObject*>(a->client_data);
        CObject* objB = static_cast<CObject*>(b->client_data);

        if (objA != nullptr && IsObjectClass(objA, CObject::CLASS_BEAM))
            return IVP_TRUE;
        if (objB != nullptr && IsObjectClass(objB, CObject::CLASS_BEAM))
            return IVP_TRUE;

        if (objA != nullptr && !IsObjectClass(objA, CObject::CLASS_SIMPLE))
            objA = nullptr;
        if (objB != nullptr && !IsObjectClass(objB, CObject::CLASS_SIMPLE))
            objB = nullptr;

        GameClientID const ownerA = objA != nullptr ? static_cast<CSimple*>(objA)->GetOwnerPlayer() : NO_CLIENT_ID;
        GameClientID const ownerB = objB != nullptr ? static_cast<CSimple*>(objB)->GetOwnerPlayer() : NO_CLIENT_ID;
        GameClientID const self = GetPlayerConnectionID();
        if (ownerA != self && ownerB != self)
            return IVP_FALSE;

        if (GetClientElapsedTime() <= s_PlayerCollisionsSuppressedUntil)
            return IVP_FALSE;
        return IVP_TRUE;
    }

    // True when the scanner of the player shows a hostile object.
    // Retail: 0x00555240
    bool ScannerSeesHostile()
    {
        IObjRW* const player = PlayerObjRW();
        if (player == nullptr)
            return false;
        CObject* const obj = PlayerCObject(player);
        if (obj == nullptr)
            return false;
        if (!IsObjectClass(obj, CObject::CLASS_SHIP))
            return false;

        CEScanner const* const scanner =
            static_cast<CEScanner*>(static_cast<CEqObj*>(obj)->GetEquipManager().FindFirst(EQUIP_TYPE_SCANNER));
        if (scanner == nullptr)
            return false;

        for (int i = 0; i < scanner->Scans.GetCount(); ++i)
        {
            IObjRW const* const target = WatchedObject(scanner->Scans.GetEntries()[i]);
            if (target == nullptr)
                continue;
            if (GetAttitudeClass(PlayerObjRW(), target) == ATTITUDE_HOSTILE)
                return true;
        }
        return false;
    }

} // namespace

// On the first call.
// Retail: 0x00552fd0
void StarSphereLayer::Load()
{
    if (!Holder.HasInstance())
    {
        if (Holder.Load(Name.Value, nullptr))
        {
            float extent = 0.0f;
            Vector center = {0.0f, 0.0f, 0.0f};
            DALib::g_Engine->GetInstanceExtent(Holder.EngineInstance, INSTANCE_EXTENT_SUBTREE, &extent,
                                             &center);
            Holder.SetPosition(&center);
            Holder.Update();
        }
        if (!Holder.HasInstance())
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: couldnt create starsphere %s",
                  __FILE__, __LINE__, Name.Value);
    }
}

// The meshes change only with the quality.
// Retail: 0x00552ea0
void StarSphereBackground::Render(CSpaceCamera* camera)
{
    if (GetGameOption(GAME_OPT_BACKGROUND_GROUP) == 0)
        return;

    if (DesiredQuality != CurrentQuality)
    {
        switch (DesiredQuality)
        {
        case STAR_SPHERE_QUALITY_NEBULAE:
            Layers[STAR_SPHERE_LAYER_NEBULAE].Load();
            Layers[STAR_SPHERE_LAYER_BASIC_STARS].Holder.Release();
            Layers[STAR_SPHERE_LAYER_COMPLEX_STARS].Holder.Release();
            break;
        case STAR_SPHERE_QUALITY_BASIC_STARS:
            Layers[STAR_SPHERE_LAYER_NEBULAE].Load();
            Layers[STAR_SPHERE_LAYER_BASIC_STARS].Load();
            Layers[STAR_SPHERE_LAYER_COMPLEX_STARS].Holder.Release();
            break;
        case STAR_SPHERE_QUALITY_COMPLEX_STARS:
            Layers[STAR_SPHERE_LAYER_NEBULAE].Load();
            Layers[STAR_SPHERE_LAYER_BASIC_STARS].Holder.Release();
            Layers[STAR_SPHERE_LAYER_COMPLEX_STARS].Load();
            break;
        default:
            Layers[STAR_SPHERE_LAYER_NEBULAE].Holder.Release();
            Layers[STAR_SPHERE_LAYER_BASIC_STARS].Holder.Release();
            Layers[STAR_SPHERE_LAYER_COMPLEX_STARS].Holder.Release();
            break;
        }
        CurrentQuality = DesiredQuality;
    }

    IFLAppearance* appearance = nullptr;
    if (DALib::g_Engine->QueryInterface(IID_IFLAppearance,
                                      reinterpret_cast<void**>(&appearance)) == 0)
    {
        if (Layers[STAR_SPHERE_LAYER_BASIC_STARS].Holder.HasInstance())
            appearance->DrawStarsphere(camera, Layers[STAR_SPHERE_LAYER_BASIC_STARS].Holder.EngineInstance);
        if (Layers[STAR_SPHERE_LAYER_COMPLEX_STARS].Holder.HasInstance())
            appearance->DrawStarsphere(camera, Layers[STAR_SPHERE_LAYER_COMPLEX_STARS].Holder.EngineInstance);
        if (Layers[STAR_SPHERE_LAYER_NEBULAE].Holder.HasInstance())
            appearance->DrawStarsphere(camera, Layers[STAR_SPHERE_LAYER_NEBULAE].Holder.EngineInstance);
    }
    if (appearance != nullptr)
        appearance->Release();
}

// Retail: 0x00552b80
StarSphereBackground::StarSphereBackground()
{
    for (int i = 0; i < STAR_SPHERE_LAYER_COUNT; ++i)
    {
        Layers[i].Holder.Construct();
        Layers[i].Name.Clear();
    }
    CurrentQuality = STAR_SPHERE_QUALITY_OFF;
    DesiredQuality = STAR_SPHERE_QUALITY_COMPLEX_STARS;
}

// Retail: 0x00552c70
StarSphereBackground::~StarSphereBackground()
{
    // The meshes are not released here.
}

// Retail: 0x00552e70
void StarSphereDraw(CSpaceCamera* camera)
{
    if (GetGameOption(GAME_OPT_BACKGROUND_GROUP) != 0 && GetGameOption(GAME_OPT_STARS) != 0)
        s_StarSphereBackground.Render(camera);
}

// 0 to 1. The next draw loads the meshes.
// Retail: 0x00552cd0
void StarSphereApplyDetail(float value)
{
    if (value > STAR_SPHERE_COMPLEX_STARS_DETAIL)
    {
        s_StarSphereBackground.DesiredQuality = STAR_SPHERE_QUALITY_COMPLEX_STARS;
        return;
    }
    if (value > STAR_SPHERE_BASIC_STARS_DETAIL)
    {
        s_StarSphereBackground.DesiredQuality = STAR_SPHERE_QUALITY_BASIC_STARS;
        return;
    }
    s_StarSphereBackground.DesiredQuality = STAR_SPHERE_QUALITY_NEBULAE;
    if (value <= STAR_SPHERE_NEBULAE_DETAIL)
        s_StarSphereBackground.DesiredQuality = STAR_SPHERE_QUALITY_OFF;
}

// Retail: 0x005556a0
Universe::ISystem const* StarSysGetSystem()
{
    return s_System;
}

// Retail: 0x00554e90
StarSystemID StarSysGetActiveSystemID()
{
    if (s_System == nullptr)
        return NO_SYSTEM_ID;
    return s_System->GetID();
}

// Retail: 0x005553a0
std::list<CNebulaEffect*>& StarSysNebulaList()
{
    return s_Nebulae;
}

// hint is tested first, then the nebulae in the order of the system file.
// Retail: 0x005553b0
CNebulaEffect* StarSysFindNebula(Vector const* pos, float* outFactor, CNebulaEffect* hint)
{
    if (GetGameOption(GAME_OPT_EFFECTS_GROUP) != 0 && GetGameOption(GAME_OPT_NEBULA) != 0)
    {
        if (hint != nullptr)
        {
            float const factor = hint->ZoneExteriorFactor(pos);
            if (factor > 0.0f)
            {
                if (outFactor != nullptr)
                    *outFactor = factor;
                return hint;
            }
        }
        for (CNebulaEffect* const nebula : s_Nebulae)
        {
            float const factor = nebula->ZoneExteriorFactor(pos);
            if (factor > 0.0f)
            {
                if (outFactor != nullptr)
                    *outFactor = factor;
                return nebula;
            }
        }
    }
    if (outFactor != nullptr)
        *outFactor = 0.0f;
    return nullptr;
}

// The fog colour inside a nebula, otherwise space_color.
// Retail: 0x005552e0
void StarSysGetFogColor(Vector const* pos, unsigned char* outRGB)
{
    float factor = 0.0f;
    CNebulaEffect* const nebula = StarSysFindNebula(pos, &factor, nullptr);
    if (nebula != nullptr && factor >= 1.0f)
    {
        ColorRGB rgb = {0.0f, 0.0f, 0.0f};
        nebula->FillFogRGB(&rgb);
        outRGB[0] = FloatToByte(rgb.r * 255.0f);
        outRGB[1] = FloatToByte(rgb.g * 255.0f);
        outRGB[2] = FloatToByte(rgb.b * 255.0f);
        return;
    }
    outRGB[0] = s_SpaceColor[0];
    outRGB[1] = s_SpaceColor[1];
    outRGB[2] = s_SpaceColor[2];
}

// Retail: 0x00555460
unsigned char const* StarSysSpaceColor()
{
    return s_SpaceColor;
}

// Retail: 0x00555470
void StarSysGetAmbientColor(unsigned char* outRGB)
{
    // The option for ambient light is added.
    int const ambient = GetGameOption(GAME_OPT_AMBIENT);
    for (int i = 0; i < 3; ++i)
    {
        int const sum = (int)s_AmbientColor[i] + ambient;
        outRGB[i] = sum > 0xff ? (unsigned char)0xff : (unsigned char)sum;
    }
}

// The archetypes of the last system stay loaded until the new system is ready.
// Retail: 0x005545a0
void StarSysEnter(StarSystemID systemID)
{
    RefreshLoadingProgress();
    s_System = Universe::GetSystem(systemID);
    // An unknown id. Freelancer 1.1 crashes here.
    if (s_System == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__,
              "Player trying to ENTER invalid system");
        return;
    }

    char path[MAX_PATH];
    Universe::GetFilename(path, s_System->GetFile());

    s_Music = SystemMusic();

    PreloadSystemObjectArchetypes(&systemID);

    PhySys::g_CollisionFilter = &StarSysCollisionFilter;
    PhySys::Startup(systemID);
    RefreshLoadingProgress();

    StarSysLoadINI(path);
    RefreshLoadingProgress();

    for (Archetype::CRootArchetype* const archetype : s_ObjectArchetypes)
        archetype->Release();
    s_ObjectArchetypes.clear();
    RefreshLoadingProgress();

    IObjRW* const player = PlayerObjRW();
    if (player != nullptr)
    {
        CObject* const obj = PlayerCObject(player);
        if (obj != nullptr && IsObjectClass(obj, CObject::CLASS_EQ_OBJ))
            static_cast<CSimple*>(obj)->Connect(GetClientObjDB());
    }

    for (Archetype::CRootArchetype* const archetype : s_KeepAliveRoots)
        archetype->Release();
    s_KeepAliveRoots.clear();
}

// The player's ship stays when the system changes. Null removes it too.
// Retail: 0x00554ab0
void StarSysLeave(IObjRW* player)
{
    if (player != nullptr)
    {
        CKeepLoadedRoots keep;
        Archetype::EnumSimples(&keep);
        Archetype::EnumShips(&keep);
        Archetype::EnumSolars(&keep);
        Archetype::EnumAsteroids(&keep);
        Archetype::EnumDynamicAsteroids(&keep);
        Archetype::EnumEquipment(&keep);
    }

    // May contain null.
    std::list<CClientGameobj*> keepObjects;
    keepObjects.push_back(static_cast<CClientGameobj*>(player));
    // The ship is no longer in a nebula.
    if (player != nullptr)
        static_cast<CClientGameobj*>(player)->ResetNebula();
    RefreshLoadingProgress();
    CliAsteroidDestroyAll();
    if (!SinglePlayer())
        CmnAsteroid::Unload(StarSysGetActiveSystemID());
    RefreshLoadingProgress();
    TradeLaneShutdown();
    ClientObjDB_ClearExcept(&keepObjects);
    // Lights that are still in use stay on.
    LightGridReset();
    CGameLight::LeaveSystem();
    PhySys::Shutdown(StarSysGetActiveSystemID());
    RefreshLoadingProgress();

    s_StarSphereBackground.Layers[STAR_SPHERE_LAYER_NEBULAE].Holder.Release();
    s_StarSphereBackground.Layers[STAR_SPHERE_LAYER_BASIC_STARS].Holder.Release();
    s_StarSphereBackground.Layers[STAR_SPHERE_LAYER_COMPLEX_STARS].Holder.Release();
    s_StarSphereBackground.CurrentQuality = STAR_SPHERE_QUALITY_OFF;
    RefreshLoadingProgress();

    SpaceDustShutdown();
    RefreshLoadingProgress();
    StarSphereDestroyAll();

    for (CNebulaEffect* const nebula : s_Nebulae)
        NebulaDestroy(nebula);
    s_Nebulae.clear();

    PlanetRingsDestroyAll();
    s_StarSysShapeDB.Clear();
    ReleaseSystemPreloads();
    RefreshLoadingProgress();
}

// Retail: 0x00554e80
void StarSysLeaveWithoutPlayer()
{
    StarSysLeave(nullptr);
}

void SystemMusic::ReadSection(INIReader& reader, char const* path)
{
    while (reader.ReadValue())
    {
        if (reader.IsValue("space"))
            m_System.Space = CreateID(reader.GetValueString());
        else if (reader.IsValue("danger"))
            m_System.Danger = CreateID(reader.GetValueString());
        else if (reader.IsValue("battle"))
            m_System.Battle = CreateID(reader.GetValueString());
        else if (reader.IsValue("explore"))
            g_Fdump(FDUMP_WARNING,
                    "%s(%d) : *** WARNING: explore music is obsolete in system file %s, valid "
                    "types are space, danger and battle",
                    __FILE__, __LINE__, path);
    }
}

// A mission's music first, then the smallest music zone the player is in, then the system.
unsigned SystemMusic::SpaceTrack() const
{
    if (m_Override.Tracks.Space != 0)
        return m_Override.Tracks.Space;

    IObjRW const* const player = PlayerObjRW();
    if (s_System != nullptr && player != nullptr)
    {
        Universe::IZone const* const zone =
            s_System->GetSmallestZoneWithPropertiesAt(&player->GetPosition(), Universe::ZONE_PROP_MUSIC);
        if (zone != nullptr)
        {
            IDString const zoneMusic = zone->GetMusic();
            if (!zoneMusic.IsEmpty())
                return zoneMusic.ID;
        }
    }
    return m_System.Space;
}

void SystemMusic::Update(float dt)
{
    ISoundSource* source = nullptr;
    if (BindClientBackgroundMusic(&source)) // holds a reference
    {
        if (source->IsFinished())
            m_Override = MusicOverride();
        source->Release();
    }

    unsigned const spaceTrack = SpaceTrack();
    unsigned const dangerTrack =
        m_Override.Tracks.Danger != 0 ? m_Override.Tracks.Danger : m_System.Danger;
    unsigned const battleTrack =
        m_Override.Tracks.Battle != 0 ? m_Override.Tracks.Battle : m_System.Battle;
    unsigned const overrideTrack = m_Override.Track;

    bool const wasBattle = m_State == MUSIC_STATE_BATTLE;
    bool const battleHit = m_BattleHit;
    m_BattleHit = false;

    bool playerJumping = false;
    {
        IObjRW const* const player = GetPlayerObjRW();
        // The player's object is a ship.
        if (player != nullptr)
            playerJumping = static_cast<CClientShipGameobj const*>(player)->GetJumpState() != JUMP_STATE_NONE;
    }

    if (wasBattle && battleHit)
    {
        m_CrossFading = true;
        m_CrossFadeTime = 0.0f;
    }
    if (m_CrossFading)
    {
        m_CrossFadeTime += dt;
        if (m_CrossFadeTime >= g_GameConsts.MusicCrossFadeDelay)
        {
            m_CrossFading = false;
            m_CrossFadeTime = 0.0f;
            m_DangerScanTime = MUSIC_DANGER_SCAN_NOW;
        }
    }

    if (overrideTrack != 0)
        m_CrossFading = false;
    else if (m_CrossFading)
        return;

    m_DangerScanTime += dt;
    if (m_DangerScanTime >= MUSIC_DANGER_SCAN_SECONDS)
    {
        m_Danger = ScannerSeesHostile();
        m_DangerScanTime = 0.0f;
    }

    MusicState state = MUSIC_STATE_SPACE;
    if (battleHit)
        state = MUSIC_STATE_BATTLE;
    else if (m_Danger)
        state = MUSIC_STATE_DANGER;
    else
        state = playerJumping ? MUSIC_STATE_SILENT : MUSIC_STATE_SPACE;
    if (overrideTrack != 0)
        state = MUSIC_STATE_OVERRIDE;

    if (state != m_State)
    {
        m_State = state;
        m_CrossFading = true;
        m_CrossFadeTime = 0.0f;
    }

    unsigned track = 0;
    switch (m_State)
    {
    case MUSIC_STATE_SPACE:
        track = spaceTrack;
        break;
    case MUSIC_STATE_DANGER:
        track = dangerTrack;
        break;
    case MUSIC_STATE_BATTLE:
        track = battleTrack;
        break;
    case MUSIC_STATE_OVERRIDE:
        track = overrideTrack;
        break;
    default:
        track = 0;
        break;
    }

    if (m_Track != track)
    {
        SetClientBackgroundMusic(track, m_Override.Loop ? SOUND_KEY_LOOP : 0u,
                                 m_Override.Fade);
        m_Track = track;
    }
}

// The surroundings of the camera, then the music for the player's ship.
// Retail: 0x00554eb0
void StarSysUpdate(float dt)
{
    CSpaceCamera* const camera = static_cast<CSpaceCamera*>(GetClientSoundListenerObject());
    if (camera != nullptr)
    {
        SpaceDustUpdate(s_System, camera);
    }
    else
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__,
              "No active camera available upon StarSys update");
    }

    if (GetGameOption(GAME_OPT_EFFECTS_GROUP) != 0)
    {
        if (GetGameOption(GAME_OPT_NEBULA) != 0 && !s_Nebulae.empty())
        {
            for (CNebulaEffect* const nebula : s_Nebulae)
                nebula->Update(camera, dt);
        }
        PlanetRingsUpdateAll(camera, dt);
    }

    if ((int)CliAsteroidRegistryCount() > 0)
    {
        if (!SinglePlayer() && GetGameOption(GAME_OPT_ASTEROIDS) != 0)
            CmnAsteroid::Update(GetClientObjDB(), dt);
        CliAsteroidUpdateFields(camera, dt);
    }

    s_Music.Update(dt);
}

// Retail: 0x00553660
bool StarSysHasVoiceMessage(VoiceProfileID voiceID, VoiceLineID msgID)
{
    for (StarSysVoiceLine const& line : s_PreloadVoices)
    {
        if (line.MsgID == msgID && line.VoiceID == voiceID)
            return true;
    }
    return false;
}

// Retail: 0x00553590
void StarSysPreloadVoiceMessage(VoiceProfileID voiceID, VoiceLineID msgID)
{
    PreloadVoiceLine(voiceID, msgID);
}

// overrideMusic replaces all other music.
// Retail: 0x00553340
void StarSysSetMusicOverride(unsigned spaceMusic, unsigned dangerMusic, unsigned battleMusic,
                             unsigned overrideMusic, float fade, bool playOnce)
{
    MusicOverride value;
    value.Tracks = {spaceMusic, dangerMusic, battleMusic};
    value.Track = overrideMusic;
    value.Fade = fade;
    value.Loop = !playOnce;
    s_Music.SetOverride(value);
}

// Retail: 0x00553380
void StarSysClearMusicOverride()
{
    s_Music.SetOverride(MusicOverride());
}

// A hit between the player and a hostile object starts the battle music.
// Retail: 0x00553250
void StarSysNoteDamage(IObjRW const* victim, DamageList const* damage)
{
    IObjRW const* const player = PlayerObjRW();
    if (player == nullptr)
        return;
    WorldObjectID const playerShipID = player->GetID();
    WorldObjectID const inflictorID = damage->InflictorID;

    bool hostileHitPlayer = false;
    if (victim->GetID() == playerShipID)
    {
        if (GetAttitudeClass(PlayerObjRW(), FindClientObject(inflictorID)) == ATTITUDE_HOSTILE)
            hostileHitPlayer = true;
    }
    if (inflictorID == playerShipID)
    {
        if (GetAttitudeClass(PlayerObjRW(), victim) == ATTITUDE_HOSTILE)
        {
            s_Music.NoteBattle();
            return;
        }
    }
    if (hostileHitPlayer)
        s_Music.NoteBattle();
}

// shipID: the ship with a new target. Only the player's ship matters.
// Retail: 0x005532d0
void StarSysNoteTargetChange(WorldObjectID shipID)
{
    IObjRW const* const player = PlayerObjRW();
    if (player == nullptr)
        return;
    if (shipID != player->GetID())
        return;
    IObjRW* const go = FindClientObject(shipID);
    if (go == nullptr)
        return;
    CObject* const obj = PlayerCObject(go);
    if (obj == nullptr)
        return;
    if (!IsObjectClass(obj, CObject::CLASS_SHIP))
        return;
    IObjRW const* const target = static_cast<CShip*>(obj)->GetTarget();
    if (target == nullptr)
        return;
    if (GetAttitudeClass(PlayerObjRW(), target) == ATTITUDE_HOSTILE)
        s_Music.NoteBattle();
}

// Retail: 0x005544d0
void StarSysSuppressPlayerCollisions(double seconds)
{
    s_PlayerCollisionsSuppressedUntil = GetClientElapsedTime() + seconds;
}

namespace
{
    CShip const* ShipOfObject(IObjInspect const* object)
    {
        CObject const* const cobject = object->Cobject();
        if (cobject == nullptr || !IsObjectClass(cobject, CObject::CLASS_SHIP))
            return nullptr;
        return static_cast<CShip const*>(cobject);
    }
} // namespace

bool IsPlayerGroupMember(IObjInspect const* playerShip, IObjInspect const* other)
{
    if (playerShip == nullptr || other == nullptr || playerShip == other)
        return false;
    CShip const* const own = ShipOfObject(playerShip);
    CShip const* const theirs = ShipOfObject(other);
    if (own == nullptr || theirs == nullptr || !theirs->IsPlayer())
        return false;
    return own->GroupID != NO_PLAYER_GROUP_ID && own->GroupID == theirs->GroupID;
}

// A missing object or a failed query counts as neutral.
// Retail: 0x0045a490
AttitudeClass GetAttitudeClass(IObjInspect const* target, IObjInspect const* viewer)
{
    if (target == nullptr || viewer == nullptr)
        return ATTITUDE_NEUTRAL;
    float attitude = 0.0f;
    if (viewer->GetAttitudeTowards(attitude, target) != 0)
        return ATTITUDE_NEUTRAL;
    if (attitude <= ATTITUDE_HOSTILE_LIMIT)
    {
        if (target == PlayerObjRW() && IsPlayerGroupMember(target, viewer))
            return ATTITUDE_NEUTRAL;
        return ATTITUDE_HOSTILE;
    }
    if (attitude < ATTITUDE_FRIENDLY_LIMIT)
        return ATTITUDE_NEUTRAL;
    return ATTITUDE_FRIENDLY;
}
