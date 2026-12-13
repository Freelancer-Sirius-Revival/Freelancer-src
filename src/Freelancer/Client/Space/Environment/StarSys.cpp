// The per-system hub: entering and leaving a system, loading the system ini, the preload lists,
// the nebula list, texture panels, the background star sphere, and the per-frame tick of them.
//
// The declarations are in StarSys.h.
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
#include "TexturePanels.h"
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
#include "Common/DecompExtended.h"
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

// Types and helpers local to this file.
namespace
{
    char const* const STAR_SYS_FILE = "E:\\FL\\Scratch\\Source\\Client\\space\\StarSys.cpp";
    char const* const STAR_SPHERE_FILE = "E:\\FL\\Scratch\\Source\\Client\\space\\StarSphere.h";

    // {voice, msg} pair of the [Archetype] voice = list.
    struct StarSysVoiceLine
    {
        unsigned VoiceID;
        unsigned MsgID;
    };

    // Roots still loaded when the previous system was left (CKeepLoadedRoots).
    std::list<Archetype::CRootArchetype*> s_KeepAliveRoots;
    // [Archetype] voice = pairs.
    std::list<StarSysVoiceLine> s_PreloadVoices;
    // [Archetype] snd = ids.
    std::list<unsigned> s_PreloadSounds;
    // [Archetype] archetype preloads.
    std::list<Archetype::CRootArchetype*> s_PreloadArchetypes;
    // [Object] archetype= preloads (PreloadSystemObjectArchetypes), released once the INI loaded.
    std::list<Archetype::CRootArchetype*> s_ObjectArchetypes;
    // The [TexturePanels] shape DB.
    ShapeDB s_StarSysShapeDB;
    // The nebulae of the current system.
    std::list<CNebulaEffect*> s_Nebulae;

    // The scripted music override (StarSysSetMusicOverride / StarSysClearMusicOverride).
    // Nothing initialises them statically in the original; StarSysEnter stores 1 / -1.0f /
    // 1000.0f on every system enter.
    unsigned char s_MusicOverrideNoFade = 0;
    float s_MusicOverrideFade = 0.0f;
    unsigned s_MusicOverrideTrack = 0;
    unsigned s_MusicOverrideBattle = 0;
    unsigned s_MusicOverrideDanger = 0;
    unsigned s_MusicOverrideSpace = 0;
    // The system's own tracks ([Music] battle/danger/space; s_MusicSystemOverride is only
    // ever zeroed).
    unsigned s_MusicSystemOverride = 0;
    unsigned s_MusicSystemBattle = 0;
    unsigned s_MusicSystemDanger = 0;
    unsigned s_MusicSystemSpace = 0;

    // The current system.
    Universe::ISystem const* s_System = nullptr;

    // Music state machine.
    // s_MusicState: the track the music state machine plays.
    enum MusicState
    {
        MUSIC_STATE_SPACE = 0,
        MUSIC_STATE_DANGER = 1,
        MUSIC_STATE_BATTLE = 2,
        MUSIC_STATE_OVERRIDE = 3,
        MUSIC_STATE_SILENT = 4 // the player's ship is jumping
    };
    int s_MusicState = MUSIC_STATE_SPACE;
    unsigned s_MusicTrack = 0;
    unsigned char s_MusicCrossFading = 0;
    float s_MusicCrossFadeTime = 0.0f;
    unsigned char s_MusicBattleHit = 0;
    float s_MusicDangerScanTime = 0.0f;
    unsigned char s_MusicDanger = 0;

    // Player collisions are not reported until this client time.
    double s_PlayerCollisionsSuppressedUntil = 0.0;

    // [System] space_color.
    unsigned char s_SpaceColor[3] = {0x00, 0x00, 0x40};

    // The player's IObjRW; the CObject behind it is IObjInspectImpl's CBase::Object.
    IObjRW* PlayerObjRW()
    {
        return GetPlayerObjRW();
    }

    CObject* PlayerCObject(IObjRW* player)
    {
        return static_cast<IObjInspectImpl*>(player)->GetCObject();
    }

    // The client ObjDB lookup.
    IObjRW* FindClientObject(unsigned id)
    {
        return ClientObjDB_FindObject(id, 0);
    }

    // Pin one [Object] archetype of the system file: resolve it by kind (0 simple, 2 solar,
    // 4 asteroid), build the companion's material cache, AddRef, remember it.
    enum PreloadArchKind
    {
        PRELOAD_ARCH_SIMPLE = 0,
        PRELOAD_ARCH_SOLAR = 2,
        PRELOAD_ARCH_ASTEROID = 4
    };
    // fileName is the system file that names the archetype.
    // Retail: 0x00553100
    void PreloadObjectArchetype(char const* name, int kind, char const* fileName)
    {
        // The original goes on with the name pointer as the archetype after a miss on a solar
        // or asteroid lookup (an error is logged) and for an unknown kind, and preloads and
        // AddRefs through it. Here the entry is skipped then (and when GetSimple finds
        // nothing), so nothing is pinned for it.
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
            unsigned const id = Archetype::GetSolarID(nick);
            if ((id & FLIDMaker::ID_VALUE_MASK) != 0)
                arch = Archetype::GetSolar(id);
            else
                g_Fdump(FDUMP_ERROR,
                        "%s(%d) : *** ERROR: %s: [Object] archetype = %s names no solar archetype; "
                        "it is not preloaded\n",
                        STAR_SYS_FILE, __LINE__, fileName, name);
        }
        else if (kind == PRELOAD_ARCH_ASTEROID)
        {
            IDString nick;
            nick.ID = CreateID(name);
            unsigned const id = Archetype::GetAsteroidID(nick);
            if ((id & FLIDMaker::ID_VALUE_MASK) != 0)
                arch = Archetype::GetAsteroid(id);
            else
                g_Fdump(FDUMP_ERROR,
                        "%s(%d) : *** ERROR: %s: [Object] archetype = %s names no asteroid "
                        "archetype; it is not preloaded\n",
                        STAR_SYS_FILE, __LINE__, fileName, name);
        }

        if (arch == nullptr)
            return;
        Archetype::CliObjPreloadMaterials(arch->Companion, false);
        arch->AddRef();
        s_ObjectArchetypes.push_back(arch);
    }

    // Acquire the message until ReleaseSystemPreloads looks it up again by both IDs.
    void PreloadVoiceLine(unsigned voiceID, unsigned msgID)
    {
        CVoiceProfile* const voice = LookupClientVoice(voiceID);
        if (voice == nullptr)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Voice %u is invalid\n", STAR_SYS_FILE, 0x2d1,
                  voiceID);
            return;
        }
        CVoiceMsg* const msg = voice->FindMessage(msgID);
        if (msg == nullptr)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Voice message %u is invalid for voice %u\n",
                  STAR_SYS_FILE, 0x2cc, msgID, voiceID);
            return;
        }
        msg->Acquire();
        StarSysVoiceLine line;
        line.VoiceID = voiceID;
        line.MsgID = msgID;
        s_PreloadVoices.push_back(line);
    }

    // Walk the system file's [Object] blocks and pin every archetype= as a solar.
    // Retail: 0x005547c0
    void PreloadSystemObjectArchetypes(unsigned const* systemID)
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

    // Copy up to capacity - 1 characters and terminate. A null source gives the empty string.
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
        // MSVCRT ftol truncates; the low byte is stored.
        return (unsigned char)(int)value;
    }

    // Load the system INI. Retail parses the file in one pass, section by section.
    // Retail: 0x00553740
    void StarSysLoadINI(char const* path)
    {
        ClientObjDB_FreeSpatial();
        SpaceResetFarClip();

        bool asteroidsLoaded = false; // once per call

        INIReader reader;
        if (!reader.Open(path, false))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: unknown system (%s)\n", STAR_SYS_FILE, 0x446,
                  path);
            ClientObjDB_RebuildSpatial(); // no close on this path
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
                while (reader.ReadValue())
                {
                    if (reader.IsValue("space"))
                        s_MusicSystemSpace = CreateID(reader.GetValueString());
                    else if (reader.IsValue("danger"))
                        s_MusicSystemDanger = CreateID(reader.GetValueString());
                    else if (reader.IsValue("battle"))
                        s_MusicSystemBattle = CreateID(reader.GetValueString());
                    else if (reader.IsValue("explore"))
                        g_Fdump(FDUMP_WARNING,
                              "%s(%d) : *** WARNING: explore music is obsolete in system file "
                              "%s, valid types are space, danger and battle",
                              STAR_SYS_FILE, 0x3c1, path);
                }
            }
            else if (reader.IsHeader("Archetype"))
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
                        unsigned const voiceID = CreateID(reader.GetValueString(0));
                        PreloadVoiceLine(voiceID, CreateID(reader.GetValueString(1)));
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
                              STAR_SYS_FILE, 0x315, reader.GetLinePtr());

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
                              STAR_SYS_FILE, 0x321, reader.GetLinePtr());
                    }
                }
            }
            else if (reader.IsHeader("Ambient"))
            {
                while (reader.ReadValue())
                {
                    if (reader.IsValue("color"))
                    {
                        g_StarSysAmbientRGB[0] = FloatToByte(reader.GetValueFloat(0));
                        g_StarSysAmbientRGB[1] = FloatToByte(reader.GetValueFloat(1));
                        g_StarSysAmbientRGB[2] = FloatToByte(reader.GetValueFloat(2));
                    }
                }
            }
            else if (reader.IsHeader("Background"))
            {
                StarSphereBackground& bg = g_StarSphereBackground;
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
                void* const mem = GameLightHeapAlloc(sizeof(CGameLight));
                CGameLight* light = nullptr;
                if (mem != nullptr)
                    light = GameLightConstruct(static_cast<CGameLight*>(mem));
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
                    CmnAsteroid::Load(s_System != nullptr ? s_System->GetID() : 0);
                    asteroidsLoaded = true;
                }
                char file[0x100];  // TString<256>
                char zone[0x40];   // TString<64>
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
                char file[0x100];  // TString<256>
                char zone[0x40];   // TString<64>
                file[0] = '\0';
                zone[0] = '\0';
                CNebulaEffect* nebula = nullptr;
                while (reader.ReadValue())
                {
                    if (reader.IsValue("file"))
                    {
                        // Every file= creates a new nebula; an earlier one of the same block is
                        // dropped without being freed, as in the original.
                        CopyTruncated(file, sizeof(file), reader.GetValueString());
                        nebula = NebulaCreate();
                    }
                    else if (reader.IsValue("zone"))
                    {
                        CopyTruncated(zone, sizeof(zone), reader.GetValueString());
                    }
                }
                if (nebula == nullptr)
                    continue;
                // A nebula lives in its zone; one whose zone the system does not have is left
                // out.
                if (Universe::GetZone(StarSysGetActiveSystemID(), zone) == nullptr)
                {
                    g_Fdump(FDUMP_ERROR,
                            "%s(%d) : *** ERROR: %s: [Nebula] file %s names zone %s, which the "
                            "system does not have; the nebula is left out\n",
                            STAR_SYS_FILE, __LINE__, path, file, zone);
                    NebulaDestroy(nebula);
                    continue;
                }
                nebula->Load(file, zone);
                s_Nebulae.push_back(nebula);
            }
        }
        reader.Close();
        ClientObjDB_RebuildSpatial();
    }

    // Drop the [Archetype] preloads of the system being left.
    // Retail: 0x00554ce0
    void ReleaseSystemPreloads()
    {
        for (std::list<Archetype::CRootArchetype*>::iterator it = s_PreloadArchetypes.begin();
             it != s_PreloadArchetypes.end(); ++it)
            (*it)->Release();
        s_PreloadArchetypes.clear();

        for (std::list<unsigned>::iterator it = s_PreloadSounds.begin();
             it != s_PreloadSounds.end(); ++it)
        {
            IDString snd;
            snd.ID = *it;
            UnloadClientSoundArch(&snd);
        }
        s_PreloadSounds.clear();

        for (std::list<StarSysVoiceLine>::iterator it = s_PreloadVoices.begin();
             it != s_PreloadVoices.end(); ++it)
        {
            CVoiceProfile* const voice = LookupClientVoice(it->VoiceID);
            if (voice == nullptr)
            {
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Voice %u is invalid\n", STAR_SYS_FILE,
                      0x354, it->VoiceID);
                continue;
            }
            CVoiceMsg* const msg = voice->FindMessage(it->MsgID);
            if (msg != nullptr)
                msg->Release();
            else
                g_Fdump(FDUMP_WARNING,
                      "%s(%d) : *** WARNING: Voice message %u is invalid for voice %u\n",
                      STAR_SYS_FILE, 0x34f, it->MsgID, it->VoiceID);
        }
        s_PreloadVoices.clear();
    }

    // The Archetype::Enum* callback of the leave path: keep every loaded root alive across the
    // system switch (released again by the next StarSysEnter).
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

    // PhySys::g_CollisionFilter while in a system: in multiplayer, collisions that involve the
    // local player's own objects are ignored until s_PlayerCollisionsSuppressedUntil.
    // Retail: 0x005544e0
    IVP_BOOL __cdecl StarSysCollisionFilter(IVP_Real_Object* a, IVP_Real_Object* b)
    {
        if (SinglePlayer())
            return IVP_TRUE;
        if (a == nullptr || b == nullptr)
            return IVP_TRUE;

        // IVP_Real_Object::client_data, the CObject back-pointer.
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

        unsigned const ownerA = objA != nullptr ? static_cast<CSimple*>(objA)->GetOwnerPlayer() : 0;
        unsigned const ownerB = objB != nullptr ? static_cast<CSimple*>(objB)->GetOwnerPlayer() : 0;
        unsigned const self = GetPlayerConnectionID();
        if (ownerA != self && ownerB != self)
            return IVP_FALSE;

        // TRUE once now > s_PlayerCollisionsSuppressedUntil (or unordered).
        if (GetClientElapsedTime() <= s_PlayerCollisionsSuppressedUntil)
            return IVP_FALSE;
        return IVP_TRUE;
    }

    // Is anything on the player's scanner hostile to the player?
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

        CEScanner* const scanner =
            static_cast<CEScanner*>(static_cast<CEqObj*>(obj)->GetEquipManager().FindFirst(EQUIP_TYPE_SCANNER));
        if (scanner == nullptr)
            return false;

        for (int i = 0; i < scanner->Scans.GetCount(); ++i)
        {
            IObjRW const* const target = WatchedObject(scanner->Scans.GetEntries()[i]);
            if (target == nullptr)
                continue;
            // GetAttitudeClass(player, target): the target's attitude towards the player.
            if (GetAttitudeClass(PlayerObjRW(), target) == ATTITUDE_HOSTILE)
                return true;
        }
        return false;
    }

} // namespace

// Load one background layer's mesh when it is not bound yet.
// Retail: 0x00552fd0
void StarSphereLayer::Load()
{
    if (!Holder.HasInstance())
    {
        if (Holder.Load(Name.Value, nullptr))
        {
            float extent = 0.0f;
            Vector center = {0.0f, 0.0f, 0.0f};
            DALib::g_Engine->GetInstanceExtent(Holder.EngineInstance, 0, &extent,
                                             &center);
            Holder.SetPosition(&center);
            Holder.Update();
        }
        if (!Holder.HasInstance())
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: couldnt create starsphere %s",
                  STAR_SPHERE_FILE, 0x35, Name.Value);
    }
    (void)Holder.HasInstance(); // the return value is unused
}

// Switch background meshes only when the quality changes. Draw the stars before the nebulae.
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
        // Draw order: basic stars, complex stars, nebulae.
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

// ------------------------------------------------------------------------ globals

unsigned char g_StarSysAmbientRGB[3] = {0, 0, 0};
unsigned char g_StarSysAmbientWorkRGB[3] = {0, 0, 0};

StarSphereBackground g_StarSphereBackground;

// ------------------------------------------------------------------------ StarSphere

// Retail: 0x00552b80
StarSphereBackground::StarSphereBackground()
{
    // Each layer: the holder constructed, the name cleared.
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
    // The original runs the holders' base destructor on the layers, last first. It only resets
    // the helper's vtable pointer; the instance is not destroyed here.
}

// Retail: 0x00552e70
void StarSphereDraw(CSpaceCamera* camera)
{
    if (GetGameOption(GAME_OPT_BACKGROUND_GROUP) != 0 && GetGameOption(GAME_OPT_STARS) != 0)
        g_StarSphereBackground.Render(camera);
}

// Select the layers for the next render without loading their meshes yet.
// Retail: 0x00552cd0
void StarSphereApplyDetail(float value)
{
    // The thresholds are doubles; every step is strictly greater.
    double const v = (double)value;
    if (v > 0.75)
    {
        g_StarSphereBackground.DesiredQuality = STAR_SPHERE_QUALITY_COMPLEX_STARS;
        return;
    }
    if (v > 0.5)
    {
        g_StarSphereBackground.DesiredQuality = STAR_SPHERE_QUALITY_BASIC_STARS;
        return;
    }
    g_StarSphereBackground.DesiredQuality = STAR_SPHERE_QUALITY_NEBULAE;
    if (!(v > 0.001))
        g_StarSphereBackground.DesiredQuality = STAR_SPHERE_QUALITY_OFF;
}

// ------------------------------------------------------------------------ StarSys

// Retail: 0x005556a0
Universe::ISystem const* StarSysGetSystem()
{
    return s_System;
}

// Retail: 0x00554e90
unsigned StarSysGetActiveSystemID()
{
    if (s_System == nullptr)
        return 0;
    return s_System->GetID();
}

// Retail: 0x005553a0
std::list<CNebulaEffect*>& StarSysNebulaList()
{
    return s_Nebulae;
}

// Try the hint first, then take the first nebula with a positive ZoneExteriorFactor in system file order.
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
        for (std::list<CNebulaEffect*>::iterator it = s_Nebulae.begin(); it != s_Nebulae.end();
             ++it)
        {
            CNebulaEffect* const nebula = *it;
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

// Full immersion samples the fog and advances background lightning. Otherwise use space_color.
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

// Return shared working storage overwritten on the next call.
// Retail: 0x00555470
unsigned char const* StarSysAmbientColor()
{
    // Base + GAME_OPT_AMBIENT, clamped at 0xff only (a signed compare).
    int const ambient = GetGameOption(GAME_OPT_AMBIENT);
    for (int i = 0; i < 3; ++i)
    {
        int const sum = (int)g_StarSysAmbientRGB[i] + ambient;
        g_StarSysAmbientWorkRGB[i] =
            sum > 0xff ? (unsigned char)0xff : (unsigned char)sum;
    }
    return g_StarSysAmbientWorkRGB;
}

// Keep the previous system's loaded archetypes alive until the new system and player are connected.
// Retail: 0x005545a0
void StarSysEnter(unsigned systemID)
{
    RefreshLoadingProgress();
    s_System = Universe::GetSystem(systemID);
    if (s_System == nullptr)
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", STAR_SYS_FILE, 0x48b,
              "Player trying to ENTER invalid system");

    // Retail continues without a test: a null system faults on the next line.
    char path[MAX_PATH];
    Universe::GetFilename(path, s_System->GetFile());

    s_MusicOverrideTrack = 0;
    s_MusicSystemOverride = 0;
    s_MusicOverrideBattle = 0;
    s_MusicSystemBattle = 0;
    s_MusicOverrideDanger = 0;
    s_MusicSystemDanger = 0;
    s_MusicOverrideSpace = 0;
    s_MusicSystemSpace = 0;
    s_MusicOverrideNoFade = 1;
    s_MusicOverrideFade = -1.0f;
    s_MusicState = MUSIC_STATE_SPACE;
    s_MusicTrack = 0;
    s_MusicCrossFading = 0;
    s_MusicCrossFadeTime = 0.0f;
    s_MusicBattleHit = 0;
    s_MusicDangerScanTime = 1000.0f;
    s_MusicDanger = 0;

    PreloadSystemObjectArchetypes(&systemID);

    PhySys::g_CollisionFilter = &StarSysCollisionFilter;
    PhySys::Startup(systemID);
    RefreshLoadingProgress();

    StarSysLoadINI(path);
    RefreshLoadingProgress();

    for (std::list<Archetype::CRootArchetype*>::iterator it = s_ObjectArchetypes.begin();
         it != s_ObjectArchetypes.end(); ++it)
        (*it)->Release();
    s_ObjectArchetypes.clear();
    RefreshLoadingProgress();

    IObjRW* const player = PlayerObjRW();
    if (player != nullptr)
    {
        CObject* const obj = PlayerCObject(player);
        if (obj != nullptr && IsObjectClass(obj, CObject::CLASS_EQ_OBJ))
            static_cast<CSimple*>(obj)->Connect(GetClientObjDB());
    }

    for (std::list<Archetype::CRootArchetype*>::iterator it = s_KeepAliveRoots.begin();
         it != s_KeepAliveRoots.end(); ++it)
        (*it)->Release();
    s_KeepAliveRoots.clear();
}

// During a system switch retain the player and pin loaded archetypes until StarSysEnter.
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

    // A local list holding player -- pushed even when player is null -- handed to
    // ClientObjDB_ClearExcept below. The Gameobj list entries are the IObjRW pointers themselves
    // (IObjRW is the Gameobj's first base).
    std::list<CClientGameobj*> keepObjects;
    keepObjects.push_back(static_cast<CClientGameobj*>(player));
    // Clears the current nebula and its fog factor and sets the nebula update timer to 10.0f.
    if (player != nullptr)
        static_cast<CClientGameobj*>(player)->ResetNebula();
    RefreshLoadingProgress();
    CliAsteroidDestroyAll();
    if (!SinglePlayer())
        CmnAsteroid::Unload(StarSysGetActiveSystemID());
    RefreshLoadingProgress();
    TradeLaneShutdown();
    // The ObjDB cleared except the list.
    ClientObjDB_ClearExcept(&keepObjects);
    // The light grid reset, then every GameLight detached and disabled, the still-referenced
    // ones re-enabled.
    LightGridReset();
    CGameLight::LeaveSystem();
    PhySys::Shutdown(StarSysGetActiveSystemID());
    RefreshLoadingProgress();

    g_StarSphereBackground.Layers[STAR_SPHERE_LAYER_NEBULAE].Holder.Release();
    g_StarSphereBackground.Layers[STAR_SPHERE_LAYER_BASIC_STARS].Holder.Release();
    g_StarSphereBackground.Layers[STAR_SPHERE_LAYER_COMPLEX_STARS].Holder.Release();
    g_StarSphereBackground.CurrentQuality = STAR_SPHERE_QUALITY_OFF;
    RefreshLoadingProgress();

    SpaceDustShutdown();
    RefreshLoadingProgress();
    StarSphereDestroyAll();

    for (std::list<CNebulaEffect*>::iterator it = s_Nebulae.begin(); it != s_Nebulae.end(); ++it)
        NebulaDestroy(*it);
    s_Nebulae.clear();

    TexturePanelsDestroyAll();
    s_StarSysShapeDB.Clear();
    ReleaseSystemPreloads();
    RefreshLoadingProgress();
}

// Retail: 0x00554e80
void StarSysLeaveWithoutPlayer()
{
    StarSysLeave(nullptr);
}

// Update the environment from the listener camera before choosing music from the player state.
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
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", STAR_SYS_FILE, 0x513,
              "No active camera available upon StarSys update");
    }

    if (GetGameOption(GAME_OPT_EFFECTS_GROUP) != 0)
    {
        // Every nebula's Update with (camera, dt).
        if (GetGameOption(GAME_OPT_NEBULA) != 0 && !s_Nebulae.empty())
        {
            for (std::list<CNebulaEffect*>::iterator it = s_Nebulae.begin();
                 it != s_Nebulae.end(); ++it)
                (*it)->Update(camera, dt);
        }
        TexturePanelsUpdateAll(camera, dt);
    }

    if ((int)CliAsteroidRegistryCount() > 0)
    {
        if (!SinglePlayer() && GetGameOption(GAME_OPT_ASTEROIDS) != 0)
            CmnAsteroid::Update(GetClientObjDB(), dt);
        CliAsteroidUpdateFields(camera, dt);
    }

    // ---- music ----
    ISoundSource* source = nullptr;
    if (BindClientBackgroundMusic(&source)) // AddRef'd
    {
        if (source->IsFinished())
            StarSysClearMusicOverride();
        source->Release();
    }

    unsigned spaceTrack = s_MusicOverrideSpace != 0 ? s_MusicOverrideSpace : s_MusicSystemSpace;
    unsigned const dangerTrack =
        s_MusicOverrideDanger != 0 ? s_MusicOverrideDanger : s_MusicSystemDanger;
    unsigned const battleTrack =
        s_MusicOverrideBattle != 0 ? s_MusicOverrideBattle : s_MusicSystemBattle;
    unsigned const overrideTrack =
        s_MusicOverrideTrack != 0 ? s_MusicOverrideTrack : s_MusicSystemOverride;

    if (s_MusicOverrideSpace == 0)
    {
        IObjRW* const player = PlayerObjRW();
        if (s_System != nullptr && player != nullptr)
        {
            // The smallest music zone at the player's position; its music replaces the
            // system's space track.
            Universe::IZone const* const zone =
                s_System->GetSmallestZoneWithPropertiesAt(&player->GetPosition(), Universe::ZONE_PROP_MUSIC);
            if (zone != nullptr)
            {
                IDString const zoneMusic = zone->GetMusic();
                if (!zoneMusic.IsEmpty())
                    spaceTrack = zoneMusic.ID;
            }
        }
    }

    bool const wasBattle = s_MusicState == MUSIC_STATE_BATTLE;
    bool const battleHit = s_MusicBattleHit == 1;
    s_MusicBattleHit = 0;

    bool playerJumping = false;
    {
        IObjRW* const player = GetPlayerObjRW();
        // The player ship Gameobj's jump state, read with no class test.
        if (player != nullptr)
            playerJumping = static_cast<CClientShipGameobj const*>(player)->GetJumpState() != 0;
    }

    // x87: the sum is stored as a float but the unrounded value is compared with
    // g_MusicCrossFadeDelay; below, or unordered, keeps fading.
    bool timeCrossFade = false;
    double crossFade = 0.0;
    if (wasBattle && battleHit)
    {
        s_MusicCrossFading = 1;
        crossFade = 0.0 + (double)dt;
        timeCrossFade = true;
    }
    else if (s_MusicCrossFading != 0)
    {
        crossFade = (double)s_MusicCrossFadeTime + (double)dt;
        timeCrossFade = true;
    }
    if (timeCrossFade)
    {
        s_MusicCrossFadeTime = (float)crossFade;
        if (crossFade >= (double)g_MusicCrossFadeDelay)
        {
            s_MusicCrossFading = 0;
            s_MusicCrossFadeTime = 0.0f;
            s_MusicDangerScanTime = 1000.0f;
        }
    }

    if (overrideTrack != 0)
        s_MusicCrossFading = 0;
    else if (s_MusicCrossFading != 0)
        return;

    // The same unrounded compare against 2.0f.
    double const scanTime = (double)s_MusicDangerScanTime + (double)dt;
    s_MusicDangerScanTime = (float)scanTime;
    if (scanTime >= 2.0)
    {
        s_MusicDanger = ScannerSeesHostile() ? 1 : 0;
        s_MusicDangerScanTime = 0.0f;
    }

    int state = MUSIC_STATE_SPACE;
    if (battleHit)
        state = MUSIC_STATE_BATTLE;
    else if (s_MusicDanger != 0)
        state = MUSIC_STATE_DANGER;
    else
        state = playerJumping ? MUSIC_STATE_SILENT : MUSIC_STATE_SPACE;
    if (overrideTrack != 0)
        state = MUSIC_STATE_OVERRIDE;

    if (state != s_MusicState)
    {
        s_MusicState = state;
        s_MusicCrossFading = 1;
        s_MusicCrossFadeTime = 0.0f;
    }

    unsigned track = 0;
    switch (s_MusicState)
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
        track = 0; // MUSIC_STATE_SILENT and anything else
        break;
    }

    if (s_MusicTrack != track)
    {
        SetClientBackgroundMusic(track, s_MusicOverrideNoFade, s_MusicOverrideFade);
        s_MusicTrack = track;
    }
}

// Retail: 0x00553660
bool StarSysHasVoiceMessage(unsigned voiceID, unsigned msgID)
{
    for (std::list<StarSysVoiceLine>::iterator it = s_PreloadVoices.begin();
         it != s_PreloadVoices.end(); ++it)
    {
        if (it->MsgID == msgID && it->VoiceID == voiceID)
            return true;
    }
    return false;
}

// Retail: 0x00553590
void StarSysPreloadVoiceMessage(unsigned voiceID, unsigned msgID)
{
    PreloadVoiceLine(voiceID, msgID);
}

// A nonzero override track takes priority over space, danger and battle music.
// Retail: 0x00553340
void StarSysSetMusicOverride(unsigned spaceMusic, unsigned dangerMusic, unsigned battleMusic,
                             unsigned overrideMusic, float fade, bool noFadeFlag)
{
    // The byte flag stores the negation of noFadeFlag.
    s_MusicOverrideSpace = spaceMusic;
    s_MusicOverrideTrack = overrideMusic;
    s_MusicOverrideDanger = dangerMusic;
    s_MusicOverrideBattle = battleMusic;
    s_MusicOverrideFade = fade;
    s_MusicOverrideNoFade = noFadeFlag ? 0 : 1;
}

// Retail: 0x00553380
void StarSysClearMusicOverride()
{
    // The original inlines the same six stores in StarSysUpdate.
    s_MusicOverrideTrack = 0;
    s_MusicOverrideBattle = 0;
    s_MusicOverrideDanger = 0;
    s_MusicOverrideSpace = 0;
    s_MusicOverrideFade = -1.0f;
    s_MusicOverrideNoFade = 1;
}

// Flag battle music for damage between the player and an object hostile to the player.
// Retail: 0x00553250
void StarSysNoteDamage(IObjRW* victim, DamageList const* damage)
{
    // The inflictor is read inline, not through GetInflictorID.
    IObjRW* const player = PlayerObjRW();
    if (player == nullptr)
        return;
    unsigned const playerID = player->GetID();
    unsigned const inflictorID = damage->InflictorID;

    bool hostileHitPlayer = false;
    if (victim->GetID() == playerID)
    {
        if (GetAttitudeClass(PlayerObjRW(), FindClientObject(inflictorID)) == ATTITUDE_HOSTILE)
            hostileHitPlayer = true;
    }
    if (inflictorID == playerID)
    {
        if (GetAttitudeClass(PlayerObjRW(), victim) == ATTITUDE_HOSTILE)
        {
            s_MusicBattleHit = 1;
            return;
        }
    }
    if (hostileHitPlayer)
        s_MusicBattleHit = 1;
}

// shipID identifies the ship changing target. Only the player ship can trigger battle music here.
// Retail: 0x005532d0
void StarSysNoteTargetChange(unsigned shipID)
{
    IObjRW* const player = PlayerObjRW();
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
    IObjRW* const target = static_cast<CShip*>(obj)->GetTarget();
    if (target == nullptr)
        return;
    if (GetAttitudeClass(PlayerObjRW(), target) == ATTITUDE_HOSTILE)
        s_MusicBattleHit = 1;
}

// Retail: 0x005544d0
void StarSysSuppressPlayerCollisions(double seconds)
{
    s_PlayerCollisionsSuppressedUntil = GetClientElapsedTime() + seconds;
}

// Helpers local to this file.
namespace
{
    // A hostile player of the player's own group counts as neutral
    // ([Group] hostile_members_shown_neutral).
    bool s_HostileGroupMembersShownNeutral = true;

    const DecompExtended::Key GROUP_ATTITUDE_KEYS[] = {
        DecompExtended::Bool("Group", "hostile_members_shown_neutral",
                           &s_HostileGroupMembersShownNeutral, true, DecompExtended::SIDE_CLIENT,
                           "Players of the player's group whose reputation makes them hostile "
                           "are shown and treated as neutral: contact and cursor colour, attack "
                           "marks, battle music, the information window and the key that "
                           "targets the nearest enemy; false shows them hostile."),
    };

    DecompExtended::Registration s_GroupAttitudeKeysRegistration(GROUP_ATTITUDE_KEYS);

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
    return own->GroupID != 0 && own->GroupID == theirs->GroupID;
}

bool IsGroupMemberShownNeutral(IObjInspect const* playerShip, IObjInspect const* other)
{
    return s_HostileGroupMembersShownNeutral && IsPlayerGroupMember(playerShip, other);
}

// Classify the viewer's attitude toward the target. Missing objects and failed queries are neutral.
// Retail: 0x0045a490
int GetAttitudeClass(IObjInspect const* target, IObjInspect const* viewer)
{
    if (target == nullptr || viewer == nullptr)
        return ATTITUDE_NEUTRAL;
    float attitude = 0.0f;
    if (viewer->GetAttitudeTowards(attitude, target) != 0)
        return ATTITUDE_NEUTRAL;
    if (attitude <= -0.6f)
    {
        if (target == PlayerObjRW() && IsGroupMemberShownNeutral(target, viewer))
            return ATTITUDE_NEUTRAL;
        return ATTITUDE_HOSTILE;
    }
    // An unordered attitude also counts as neutral.
    if (!(attitude >= 0.6f))
        return ATTITUDE_NEUTRAL;
    return ATTITUDE_FRIENDLY;
}
