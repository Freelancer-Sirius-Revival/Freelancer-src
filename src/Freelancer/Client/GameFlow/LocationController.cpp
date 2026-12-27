// The bases and rooms of the client and the change from one to another.
//
// Retail: freelancer.exe, Client\Gf\LocationController.cpp.

#include "LocationController.h"

#include "NeuroNet/Economy/BaseMarket.h"
#include "NeuroNet/Economy/NNInventory.h"
#include "MirrorPropertyBucket.h"
#include "Common/Audio/ClientSoundArch.h"
#include "Common/Audio/SoundConfig.h"
#include "Core/Player.h"
#include "GF.h"
#include "Network/LoginMgr.h"
#include "Core/MainCommandHandler.h"
#include "Interface/Win3D.h"
#include "Interface/WinControl.h"
#include "NavBar.h"
#include "NeuroNet/NNArrivalText.h"
#include "NeuroNet/Missions/NNStoryStar.h"
#include "Space/PlayerSpawn.h"
#include "RoomControl.h"
#include "Network/ServerConnect.h"
#include "Interface/Win3DRenderables.h"

#include "Common/CmnMisc.h"

#include "DALib/DALib.h"
#include "RendComp/RendComp.h"
#include "Common/Archetype.h"
#include "Common/Graphics/MeshHolder.h"
#include "Common/Csys.h"
#include "Common/FLIDMaker.h"
#include "Common/IObjInspectImpl.h"
#include "Common/ScriptBehavior.h"
#include "Common/INIReader.h"
#include "Common/DecompExtended.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "Common/Universe.h"
#include "DACOM/DACOM.h"

#include <initializer_list>
#include <list>
#include <map>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

namespace
{
    // Start the sounds of the next room even when they do not loop.
    bool s_LocationKeepAudio = false;

    // The bases with their rooms. The maps and other code keep pointers to the entries, so they are
    // in lists. A room id is CreateID("%X_%s", BaseID, nickname).
    //
    // What the client knows about a loaded base. Complete of each list is set when the server has
    // sent the whole list; LoadLocationBase waits for it.
    struct LocationBaseRuntime
    {
        MirrorPropertyBucket<MissionVendorProperties> MissionOffers;
        MirrorPropertyBucket<NewsBroadcastProperties> News;
        ClientMarket Market;
        BaseRoomID StartLocationID; // start room of the server, 0 = none
    };

    // What the server sent about a loaded room.
    struct LocationRoomState
    {
        MirrorPropertyBucket<CharacterProperties> Characters;
        MirrorPropertyBucket<ScriptBehavior> ScriptBehaviors;
        MirrorPropertyBucket<AmbientScriptProperties> AmbientScripts;
    };

    struct LocationRoomEntry
    {
        RoomData* Room;
        LocationRoomState* State;
        CRoomRuntime* Runtime;
        int RefCount;
    };

    struct LocationBaseEntry
    {
        BaseData* Base;
        LocationBaseRuntime* Runtime;
        int RefCount;
        std::list<LocationRoomEntry> Rooms;
    };

    std::list<LocationBaseEntry> s_LocationBases;
    std::map<BaseRoomID, LocationRoomEntry*> s_LocationRooms;
    std::map<UniverseBaseID, LocationBaseEntry*> s_LocationBaseByID;

    void UnloadLocationBase(UniverseBaseID baseID);
    LocationBaseEntry* FindLocationBaseEntry(UniverseBaseID baseID);
    LocationRoomEntry* FindLocationRoomEntry(BaseRoomID locationID);
    void EnsureRoomRuntime(LocationRoomEntry* entry, BaseRoomID locationID);
    IServer* GetLocationServer();

    UniverseBaseID s_LocationCurrentBase = NO_BASE_ID;
    BaseRoomID s_LocationCurrentRoom = NO_ROOM_ID;
    // The entry of the current room; null while there is none.
    LocationRoomEntry* s_LocationCurrentRoomEntry = nullptr;
    // The queued change and its time in seconds.
    BaseRoomID s_LocationPendingRoom = NO_ROOM_ID;
    bool s_LocationPendingAudio = false;
    float s_LocationPendingElapsed = 0.0f;
    float s_LocationPendingDelay = 0.0f;
    // CreateID of the nickname of the space object with this `base =`.
    WorldObjectID s_LocationBaseSolarID = NO_OBJECT_ID;
    bool s_LocationInTransition = false;
    bool s_LocationNoServerNotify = false;

    // Runs before the lists above are destroyed.
    struct LocationControllerTeardown
    {
        // Retail: 0x00438fd0
        ~LocationControllerTeardown()
        {
            ClearClientLocationMaps();
        }
    };
    LocationControllerTeardown s_LocationControllerTeardown;

    // Retail: 0x0043bab0
    void ApplyLocationAudio(BaseRoomID locationID)
    {
        // Modded data can name a room that does not exist.
        LocationRoomEntry const* const entry = FindLocationRoomEntry(locationID);
        if (entry == nullptr)
            return;
        RoomData const* const room = entry->Room;

        unsigned musicID = room->Music.ID;
        unsigned ambientID = room->Ambient.ID;
        if (!s_LocationKeepAudio)
        {
            if (!room->MusicLoop)
                musicID = 0;
            if (!room->AmbientLoop)
                ambientID = 0;
        }

        SetClientBackgroundMusic(musicID, room->MusicLoop ? SOUND_KEY_LOOP : 0u,
                                 MUSIC_FADE_DEFAULT);
        SetClientBackgroundAmbient(ambientID, room->AmbientLoop ? SOUND_KEY_LOOP : 0u,
                                   MUSIC_FADE_DEFAULT);
        s_LocationKeepAudio = false;

        // music_fade_time
        float fadeSeconds = 0.f;
        GetClientDuckingConfig(nullptr, nullptr, &fadeSeconds);
        SnapClientAudioFade(SILENCE_DB);
        SetClientAudioFade(FULL_VOLUME_DB, fadeSeconds);
    }
} // namespace

void SetClientLocationNoServerNotify(bool disabled)
{
    s_LocationNoServerNotify = disabled;
}

void ApplyClientLocationAudio(BaseRoomID locationID)
{
    ApplyLocationAudio(locationID);
}

void SetClientLocationKeepAudio()
{
    s_LocationKeepAudio = true;
}

// Retail: 0x004393b0
void BuildClientLocationMaps()
{
    BaseDataList* const baseList = BaseDataListGet();
    std::list<BaseData*> const* const baseDataItems = baseList->GetBaseDataList();
    for (BaseData* const base : *baseDataItems)
    {
        s_LocationBases.push_back(LocationBaseEntry());
        LocationBaseEntry& entry = s_LocationBases.back();
        entry.Base = base;
        entry.Runtime = nullptr;
        entry.RefCount = 0;

        for (RoomData* const room : base->Rooms)
        {
            LocationRoomEntry roomEntry;
            roomEntry.Room = room;
            roomEntry.State = nullptr;
            roomEntry.Runtime = nullptr;
            roomEntry.RefCount = 0;
            entry.Rooms.push_back(roomEntry);
        }
    }

    for (LocationBaseEntry& base : s_LocationBases)
    {
        s_LocationBaseByID.insert(
            std::map<UniverseBaseID, LocationBaseEntry*>::value_type(base.Base->BaseID, &base));
        for (LocationRoomEntry& room : base.Rooms)
        {
            s_LocationRooms.insert(std::map<BaseRoomID, LocationRoomEntry*>::value_type(
                room.Room->RoomID, &room));
        }
    }
}

// Retail: 0x00439260
void ClearClientLocationMaps()
{
    for (LocationBaseEntry const& base : s_LocationBases)
    {
        for (LocationRoomEntry const& room : base.Rooms)
        {
            BaseRoomID const locationID = room.Room->RoomID;
            LocationRoomEntry* const roomEntry = FindLocationRoomEntry(locationID);
            if (roomEntry->RefCount > 0)
            {
                UnloadClientLocationRoomState(locationID);
                roomEntry->RefCount = 0;
            }
        }

        UniverseBaseID const baseID = base.Base->BaseID;
        LocationBaseEntry* const baseEntry = FindLocationBaseEntry(baseID);
        if (baseEntry->RefCount > 0)
        {
            UnloadLocationBase(baseID);
            baseEntry->RefCount = 0;
        }
    }

    s_LocationBases.clear();
    s_LocationRooms.clear();
    s_LocationBaseByID.clear();

    CNavBar::DestroyBar();
}

RoomData* LookupClientLocationRoom(BaseRoomID locationID)
{
    // Decomp-only: null for an unknown room; the original crashes.
    std::map<BaseRoomID, LocationRoomEntry*>::const_iterator it = s_LocationRooms.find(locationID);
    if (it == s_LocationRooms.end() || it->second == nullptr)
        return nullptr;
    return it->second->Room;
}

// Retail: 0x0043a2b0
BaseData* LookupClientLocationBase(UniverseBaseID baseID)
{
    return FindLocationBaseEntry(baseID)->Base;
}

namespace
{
    // [Log] warn_missing_start_location
    bool s_WarnMissingStartLocation = false;

    const DecompExtended::Key LOCATION_KEYS[] = {
        DecompExtended::Bool("Log", "warn_missing_start_location", &s_WarnMissingStartLocation,
                           false, DecompExtended::SIDE_CLIENT,
                           "Warn, as the original does, when the local server supplies no start "
                           "room and the client uses the base's default room."),
    };

    DecompExtended::Registration s_LocationKeysRegistration(LOCATION_KEYS);

    // Retail: 0x00439590
    LocationBaseEntry* FindLocationBaseEntry(UniverseBaseID baseID)
    {
        std::map<UniverseBaseID, LocationBaseEntry*>::const_iterator it =
            s_LocationBaseByID.find(baseID);
        if (it != s_LocationBaseByID.end())
            return it->second;
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Could not find base id %d\n",
              __FILE__, __LINE__, (unsigned)baseID);
        return nullptr;
    }

    // Ends the game when the base has no ini file: without rooms there is nothing to show.
    LocationBaseEntry* FindEnteredBaseEntry(UniverseBaseID baseID)
    {
        LocationBaseEntry* const entry = FindLocationBaseEntry(baseID);
        if (entry == nullptr)
        {
            DACOM_FatalError(__FILE__, __LINE__,
                             "The player enters base 0x%08x, which has no base ini file in "
                             "universe.ini; the game cannot go on",
                             (unsigned)baseID);
        }
        return entry;
    }

    // Retail: 0x00439610
    LocationRoomEntry* FindLocationRoomEntry(BaseRoomID locationID)
    {
        std::map<BaseRoomID, LocationRoomEntry*>::const_iterator it =
            s_LocationRooms.find(locationID);
        if (it != s_LocationRooms.end())
            return it->second;
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Could not find location id %d\n",
              __FILE__, __LINE__, (unsigned)locationID);
        return nullptr;
    }

    // Waits until the server has set every flag. Without an answer the player leaves the game
    // (single player) or the server, and the result is false.
    bool WaitForServerLists(std::initializer_list<bool*> completeFlags)
    {
        for (bool* const complete : completeFlags)
        {
            if (WaitForServerResponse(complete, SERVER_WAIT_DIALOG_SECONDS,
                                      SERVER_WAIT_LIMIT_SECONDS) != SERVER_WAIT_ANSWERED)
            {
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__,
                      "Synchronization failed\n");
                *complete = false;
            }
            if (*complete)
                continue;

            if (SinglePlayer())
                SetClientQuitRequested(true);
            else
                g_ServerDisconnected = true;
            return false;
        }
        return true;
    }

    // Loads a room that is not loaded yet. Waits until the server has sent its characters,
    // behaviours and ambient scripts.
    // Retail: 0x00439d80
    void EnsureRoomRuntime(LocationRoomEntry* entry, BaseRoomID locationID)
    {
        // Only logs an error when the base is missing.
        FindLocationBaseEntry(entry->Room->BaseID);
        entry->State = new LocationRoomState();
        IServer* const server = GetLocationServer();
        if (server != nullptr)
            server->LocationInfoRequest(locationID, GetPlayerConnectionID(), true);
        entry->Runtime = CRoomRuntime::Create(entry->Room);
        if (!s_LocationNoServerNotify &&
            !WaitForServerLists({&entry->State->Characters.Complete,
                                 &entry->State->ScriptBehaviors.Complete,
                                 &entry->State->AmbientScripts.Complete}))
        {
            return;
        }
        entry->Runtime->PlayScenes();
        CNavBar::Ensure();
    }

    // Loads a base that is not loaded yet. Waits until the server has sent its missions and news.
    // Retail: 0x004397a0
    void LoadLocationBase(LocationBaseEntry* entry, UniverseBaseID baseID)
    {
        entry->Runtime = new LocationBaseRuntime();
        entry->Runtime->StartLocationID = NO_ROOM_ID;

        for (LocationRoomEntry const& room : entry->Rooms)
        {
            room.Room->Load();
        }

        if (s_LocationNoServerNotify)
            return;

        entry->Runtime->MissionOffers.Complete = false;
        entry->Runtime->News.Complete = false;
        IServer* const server = GetLocalServerInterface();
        if (server != nullptr)
            server->BaseInfoRequest(baseID, GetPlayerConnectionID(), true);

        if (!WaitForServerLists({&entry->Runtime->MissionOffers.Complete, &entry->Runtime->News.Complete}))
            return;

        // One random number is drawn when there is news, although nothing uses it.
        MetaNode<NewsBroadcastProperties>* firstNews = nullptr;
        if (entry->Runtime->News.List.Traverse(firstNews, true))
            rand();

        ClientMarketFill(&entry->Runtime->Market, entry->Base->PriceVariance, nullptr);

        // The first object of the system that docks at this base.
        WorldObjectID solarID = NO_OBJECT_ID;
        if (GetLocalServerInterface() != nullptr)
        {
            Universe::ISystem const* const system =
                Universe::GetSystem(GetPlayerStarSystemID());
            Universe::SystemObject object;
            object.Nickname.Length = 0;
            object.Nickname.Data[0] = '\0';
            object.Reputation.Length = 0;
            object.Reputation.Data[0] = '\0';
            object.NextRing.Length = 0;
            object.NextRing.Data[0] = '\0';
            object.PrevRing.Length = 0;
            object.PrevRing.Data[0] = '\0';
            if (system == nullptr)
            {
                g_Fdump(FDUMP_ERROR,
                        "%s(%d) : *** ERROR: the system of base 0x%08x is not in universe.ini\n",
                        __FILE__, __LINE__, (unsigned)baseID);
            }
            unsigned const objectCount =
                system != nullptr ? (unsigned)system->GetObjectCount() : 0;
            for (unsigned objectIndex = 0; objectIndex < objectCount; ++objectIndex)
            {
                if (!system->GetSystemObject(objectIndex, &object))
                    continue;
                if (object.BaseID == baseID)
                {
                    solarID = (WorldObjectID)CreateID(object.Nickname.Data);
                    break;
                }
            }
        }
        // Shows the description and the lists of the dealers in the infocard of the base.
        s_LocationBaseSolarID = solarID;
        if (solarID != NO_OBJECT_ID)
        {
            unsigned char visitFlags = GetPlayerVisitFlags((unsigned)solarID);
            visitFlags |= VISIT_EXTRA_INFO | VISIT_COMMODITIES | VISIT_EQUIPMENT | VISIT_SHIPS;
            SetPlayerVisitFlags((unsigned)solarID, visitFlags, true);
        }

        StoryStarForgetLastObjective();
    }

    // Null while the server is not told about bases and rooms.
    IServer* GetLocationServer()
    {
        if (s_LocationNoServerNotify)
            return nullptr;
        return GetLocalServerInterface();
    }

    // The base must be known. The data of its rooms stays loaded.
    // Retail: 0x00439b50
    void UnloadLocationBase(UniverseBaseID baseID)
    {
        LocationBaseEntry* const found = FindLocationBaseEntry(baseID);
        IServer* const server = GetLocationServer();
        if (server != nullptr)
            server->BaseInfoRequest(baseID, GetPlayerConnectionID(), false);
        delete found->Runtime;
        found->Runtime = nullptr;
    }
} // namespace

// An unknown base or room is logged. The functions that change something then do nothing; the
// others need a known base or room.

// Retail: 0x0043a8d0
void* GetClientLocationBaseRuntime(UniverseBaseID baseID)
{
    LocationBaseEntry const* const entry = FindLocationBaseEntry(baseID);
    return static_cast<void*>(entry->Runtime);
}

MirrorPropertyBucket<MissionVendorProperties>* GetClientLocationBaseMissionOffers(UniverseBaseID baseID)
{
    LocationBaseEntry const* const entry = FindLocationBaseEntry(baseID);
    return &entry->Runtime->MissionOffers;
}

// Retail: 0x0043a630
MirrorPropertyBucket<NewsBroadcastProperties>* GetClientLocationBaseNews(UniverseBaseID baseID)
{
    LocationBaseEntry const* const entry = FindLocationBaseEntry(baseID);
    return &entry->Runtime->News;
}

// Retail: 0x0043a510
ClientMarket* GetClientLocationBaseMarket(UniverseBaseID baseID)
{
    LocationBaseEntry const* const entry = FindLocationBaseEntry(baseID);
    return &entry->Runtime->Market;
}

// Retail: 0x0043b630
BaseData* GetClientCurrentLocationBaseData()
{
    LocationBaseEntry const* const entry = FindLocationBaseEntry(s_LocationCurrentBase);
    return entry->Base;
}

// Retail: 0x0043a5a0
void SetClientLocationBaseStartLocation(UniverseBaseID baseID, BaseRoomID locationID)
{
    if (locationID != NO_ROOM_ID && LookupClientLocationRoom(locationID) == nullptr)
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Start location 0x%08x of base 0x%08x is no room of any base; "
              "the base's start room is used\n",
              __FILE__, __LINE__, (unsigned)locationID, (unsigned)baseID);
        locationID = NO_ROOM_ID;
    }
    LocationBaseEntry* const entry = FindLocationBaseEntry(baseID);
    if (entry != nullptr && entry->Runtime != nullptr)
        entry->Runtime->StartLocationID = locationID;
}

// Retail: 0x0043aaf0
void SetClientLocationBaseMissionListComplete(UniverseBaseID baseID)
{
    LocationBaseEntry* const entry = FindLocationBaseEntry(baseID);
    if (entry != nullptr && entry->Runtime != nullptr)
        entry->Runtime->MissionOffers.Complete = true;
}

// Retail: 0x0043a960
void UpsertClientLocationBaseMissionOffer(MissionVendorProperties const& offer)
{
    LocationBaseEntry const* const entry = FindLocationBaseEntry(offer.BaseID);
    if (entry != nullptr && entry->Runtime != nullptr)
        entry->Runtime->MissionOffers.Upsert(offer);
}

// Retail: 0x0043a9f0
void EraseClientLocationBaseMissionOffer(UniverseBaseID baseID, unsigned long key)
{
    LocationBaseEntry const* const entry = FindLocationBaseEntry(baseID);
    if (entry != nullptr && entry->Runtime != nullptr)
        entry->Runtime->MissionOffers.Erase(key);
}

// Retail: 0x0043a6c0
void UpsertClientLocationBaseNews(NewsBroadcastProperties const& news)
{
    LocationBaseEntry const* const entry = FindLocationBaseEntry(news.BaseID);
    if (entry != nullptr && entry->Runtime != nullptr)
        entry->Runtime->News.Upsert(news);
}

// Retail: 0x0043a750
void EraseClientLocationBaseNews(UniverseBaseID baseID, unsigned long key)
{
    LocationBaseEntry const* const entry = FindLocationBaseEntry(baseID);
    if (entry != nullptr && entry->Runtime != nullptr)
        entry->Runtime->News.Erase(key);
}

// Retail: 0x0043a860
void SetClientLocationBaseNewsListComplete(UniverseBaseID baseID)
{
    LocationBaseEntry* const entry = FindLocationBaseEntry(baseID);
    if (entry != nullptr && entry->Runtime != nullptr)
        entry->Runtime->News.Complete = true;
}

// Retail: 0x0043ab60
void* GetClientLocationRoomState(BaseRoomID locationID)
{
    LocationRoomEntry const* const entry = FindLocationRoomEntry(locationID);
    return static_cast<void*>(entry->State);
}

namespace
{
    // Null for an unknown room.
    LocationRoomState* FindClientLocationRoomState(BaseRoomID locationID)
    {
        LocationRoomEntry const* const entry = FindLocationRoomEntry(locationID);
        return (entry != nullptr) ? entry->State : nullptr;
    }
} // namespace

// Retail: 0x0043abf0
void UpsertClientLocationRoomCharacter(CharacterProperties const& character)
{
    LocationRoomState* const state = FindClientLocationRoomState(character.RoomID);
    if (state != nullptr)
        state->Characters.Upsert(character);
    LocationRoomEntry* const entry = FindLocationRoomEntry(character.RoomID);
    if (entry != nullptr && entry->Runtime != nullptr)
        entry->Runtime->UpdateCharacter(character);
}

// Retail: 0x0043ace0
void SetClientLocationRoomCharactersComplete(BaseRoomID locationID)
{
    LocationRoomState* const state = FindClientLocationRoomState(locationID);
    if (state != nullptr)
        state->Characters.Complete = true;
}

// Retail: 0x0043ade0
void UpsertClientLocationRoomScriptBehavior(ScriptBehavior const& behavior)
{
    LocationRoomState* const state = FindClientLocationRoomState(behavior.LocationID);
    if (state != nullptr)
        state->ScriptBehaviors.Upsert(behavior);
}

// Retail: 0x0043ae70
void EraseClientLocationRoomScriptBehavior(BaseRoomID locationID, unsigned long key)
{
    LocationRoomState* const state = FindClientLocationRoomState(locationID);
    if (state != nullptr)
        state->ScriptBehaviors.Erase(key);
}

// Retail: 0x0043af80
void SetClientLocationRoomScriptBehaviorsComplete(BaseRoomID locationID)
{
    LocationRoomState* const state = FindClientLocationRoomState(locationID);
    if (state != nullptr)
        state->ScriptBehaviors.Complete = true;
}

// Retail: 0x0043b080
void UpsertClientLocationRoomAmbientScript(AmbientScriptProperties const& script)
{
    LocationRoomState* const state = FindClientLocationRoomState(script.RoomID);
    if (state != nullptr)
        state->AmbientScripts.Upsert(script);
}

// Retail: 0x0043b110
void EraseClientLocationRoomAmbientScript(BaseRoomID locationID, unsigned long key)
{
    LocationRoomState* const state = FindClientLocationRoomState(locationID);
    if (state != nullptr)
        state->AmbientScripts.Erase(key);
}

// Retail: 0x0043b220
void SetClientLocationRoomAmbientScriptsComplete(BaseRoomID locationID)
{
    LocationRoomState* const state = FindClientLocationRoomState(locationID);
    if (state != nullptr)
        state->AmbientScripts.Complete = true;
}

MirrorPropertyBucket<CharacterProperties>* GetClientLocationRoomCharacters(BaseRoomID locationID)
{
    // The room must be known.
    LocationRoomState* const state = FindClientLocationRoomState(locationID);
    return &state->Characters;
}

// Retail: 0x0043ad50
MirrorPropertyBucket<ScriptBehavior>* GetClientLocationRoomScriptBehaviors(BaseRoomID locationID)
{
    // The room must be known.
    LocationRoomState* const state = FindClientLocationRoomState(locationID);
    return &state->ScriptBehaviors;
}

// Retail: 0x0043aff0
MirrorPropertyBucket<AmbientScriptProperties>* GetClientLocationRoomAmbientScripts(
    BaseRoomID locationID)
{
    // The room must be known.
    LocationRoomState* const state = FindClientLocationRoomState(locationID);
    return &state->AmbientScripts;
}

// Retail: 0x0043a340
bool IsClientLocationRoomLoaded(BaseRoomID locationID)
{
    // The room change that follows logs the error for an unknown room.
    LocationRoomEntry const* const entry = FindLocationRoomEntry(locationID);
    if (entry == nullptr)
        return false;
    return entry->Room->Loaded;
}

// Retail: 0x0043a460
CRoomRuntime* GetClientCurrentLocationRuntime()
{
    if (!IsSetID(s_LocationCurrentRoom))
        return nullptr;
    LocationRoomEntry const* const entry = FindLocationRoomEntry(s_LocationCurrentRoom);
    if (entry == nullptr)
        return nullptr;
    return entry->Runtime;
}

// Retail: 0x0043a080
void UnloadClientLocationRoomState(BaseRoomID locationID)
{
    LocationRoomEntry* entry = FindLocationRoomEntry(locationID);
    IServer* const server = GetLocationServer();
    if (server != nullptr)
        server->LocationInfoRequest(locationID, GetPlayerConnectionID(), false);

    if (entry->Runtime != nullptr)
        DestroyRoomRuntime(entry->Runtime);
    entry->Runtime = nullptr;
    delete entry->State;
    entry->State = nullptr;
}

// Retail: 0x00438c90
ICamera* GetClientRoomCamera()
{
    if (!IsSetID(s_LocationCurrentRoom))
        return nullptr;
    LocationRoomEntry const* const entry = FindLocationRoomEntry(s_LocationCurrentRoom);
    if (entry == nullptr || entry->Runtime == nullptr)
        return nullptr;
    return GetRoomRuntimeCamera(entry->Runtime);
}

namespace
{
    // The inventory window resets its ship dealer.
    // Retail: 0x00439220
    void NotifyInventoryLocationLeft()
    {
        CWin3D* const inventory = Win3DFindByName("NN_Inventory");
        if (inventory == nullptr)
            return;
        static_cast<CNNInventory*>(inventory)->LocationLeft();
    }

    // Leaves the current room, if there is one. The last user unloads it.
    // Retail: 0x0043b970
    void LeaveCurrentRoom()
    {
        BaseRoomID const location = s_LocationCurrentRoom;
        if (!IsSetID(location))
            return;
        NNArrivalTextDestroy();
        LocationRoomEntry* const entry = FindLocationRoomEntry(location);
        entry->RefCount -= 1;
        if (entry->RefCount == 0)
            UnloadClientLocationRoomState(location);
        IServer* const server = GetLocationServer();
        if (server != nullptr)
            server->LocationExit(location, GetPlayerConnectionID());
        s_LocationCurrentRoom = NO_ROOM_ID;
        s_LocationCurrentRoomEntry = nullptr;
        NotifyInventoryLocationLeft();
    }

    // The last user unloads the base.
    void LeaveBase(UniverseBaseID baseID)
    {
        LocationBaseEntry* const entry = FindLocationBaseEntry(baseID);
        entry->RefCount -= 1;
        if (entry->RefCount == 0)
            UnloadLocationBase(baseID);
        IServer* const server = GetLocationServer();
        if (server != nullptr)
            server->BaseExit(baseID, GetPlayerConnectionID());
        s_LocationCurrentBase = NO_BASE_ID;
        CNavBar::DestroyBar();
    }

    // The base of a room; 0 for no or an unknown room.
    UniverseBaseID LocationBaseOf(BaseRoomID location)
    {
        if (location == NO_ROOM_ID)
            return NO_BASE_ID;
        RoomData const* const room = BaseDataListGet()->GetUnloadedRoomData(location);
        if (room == nullptr)
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Could not find location %d\n",
                  __FILE__, __LINE__, (unsigned)location);
            return NO_BASE_ID;
        }
        LocationBaseEntry const* const entry = FindLocationBaseEntry(room->BaseID);
        if (entry == nullptr)
            return NO_BASE_ID;
        return entry->Base->BaseID;
    }
} // namespace

// Retail: 0x00439200
void ResetClientLocationController()
{
    s_LocationCurrentBase = NO_BASE_ID;
    s_LocationCurrentRoom = NO_ROOM_ID;
    s_LocationCurrentRoomEntry = nullptr;
    s_LocationPendingRoom = NO_ROOM_ID;
    s_LocationPendingAudio = false;
    s_LocationPendingElapsed = 0.0f;
    s_LocationPendingDelay = 0.0f;
    s_LocationInTransition = false;
}

// Retail: 0x00439540
void TickClientLocationController(float deltaSeconds)
{
    BaseRoomID const pending = s_LocationPendingRoom;
    if (!IsSetID(pending))
        return;
    s_LocationPendingElapsed += deltaSeconds;
    if (s_LocationPendingElapsed < s_LocationPendingDelay ||
        s_LocationPendingElapsed != s_LocationPendingElapsed ||
        s_LocationPendingDelay != s_LocationPendingDelay)
    {
        return;
    }
    if (LookupClientLocationRoom(pending) == nullptr)
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Room change to location 0x%08x, which is no room of any base, "
              "is refused\n",
              __FILE__, __LINE__, (unsigned)pending);
        s_LocationPendingRoom = NO_ROOM_ID;
        s_LocationPendingAudio = false;
        return;
    }
    ChangeClientLocation(pending);
    if (s_LocationPendingAudio)
        ApplyLocationAudio(s_LocationPendingRoom);
    s_LocationPendingRoom = NO_ROOM_ID;
    s_LocationPendingAudio = false;
}

// Retail: 0x0043ba90
void QueueClientLocationChange(BaseRoomID location, float delay, bool withAudio)
{
    s_LocationPendingRoom = location;
    s_LocationPendingAudio = withAudio;
    s_LocationPendingElapsed = 0.0f;
    s_LocationPendingDelay = delay;
}

// Retail: 0x0043b290
void EnterClientLocationBase(UniverseBaseID baseID)
{
    SetClientLocationBase(baseID);

    BaseRoomID startLocation = FindLocationBaseEntry(baseID)->Runtime->StartLocationID;
    if (startLocation == NO_ROOM_ID)
    {
        if (s_WarnMissingStartLocation && GetLocalServerInterface() != nullptr)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__,
                  "Failed to get start location\n");
        }
        startLocation = FindLocationBaseEntry(baseID)->Base->StartRoomID;
    }

    if (LookupClientLocationRoom(startLocation) == nullptr)
    {
        DACOM_FatalError(__FILE__, __LINE__,
                         "Base 0x%08x has start room 0x%08x, which is no room of the base in its "
                         "base ini file; the game cannot go on",
                         (unsigned)baseID, (unsigned)startLocation);
    }

    ApplyLocationAudio(startLocation);
    ChangeClientLocation(startLocation);
}

// Retail: 0x0043b570
void SetClientLocationBase(UniverseBaseID baseID)
{
    s_LocationCurrentBase = baseID;
    IServer* const server = GetLocationServer();
    if (server != nullptr)
        server->BaseEnter(baseID, GetPlayerConnectionID());
    LocationBaseEntry* const entry = FindEnteredBaseEntry(baseID);
    if (entry->RefCount == 0)
        LoadLocationBase(entry, baseID);
    entry->RefCount += 1;
}

// Retail: 0x0043b6b0
void ChangeClientLocation(BaseRoomID location)
{
    s_LocationInTransition = true;

    UniverseBaseID const oldBase = LocationBaseOf(s_LocationCurrentRoom);
    UniverseBaseID const newBase = LocationBaseOf(location);

    LeaveCurrentRoom();
    if (oldBase != NO_BASE_ID && newBase != NO_BASE_ID && oldBase != newBase)
    {
        LeaveBase(oldBase);
        SetClientLocationBase(newBase);
        SetPlayerBaseID(newBase);
        SetPlayerLocationID(location);
        SetGameflowLocationBase(newBase);
    }

    s_LocationCurrentRoom = location;
    s_LocationCurrentRoomEntry = location != NO_ROOM_ID ? FindLocationRoomEntry(location) : nullptr;
    // The queued room itself stays, because TickClientLocationController still needs it.
    s_LocationPendingElapsed = 0.0f;
    s_LocationPendingDelay = 0.0f;

    IServer* const server = GetLocationServer();
    if (server != nullptr)
        server->LocationEnter(location, GetPlayerConnectionID());

    LocationRoomEntry* const roomEntry = FindLocationRoomEntry(s_LocationCurrentRoom);
    if (roomEntry == nullptr)
    {
        DACOM_FatalError(__FILE__, __LINE__,
                         "The player enters location 0x%08x, which is no room of a base ini "
                         "file; the game cannot go on",
                         (unsigned)s_LocationCurrentRoom);
    }
    if (roomEntry->RefCount == 0)
        EnsureRoomRuntime(roomEntry, s_LocationCurrentRoom);
    roomEntry->RefCount += 1;
    s_LocationInTransition = false;
}

// Retail: 0x0043b3e0
void LeaveClientLocationBase()
{
    UniverseBaseID const base = s_LocationCurrentBase;
    if (!IsSetID(base))
        return;

    LeaveCurrentRoom();
    LeaveBase(base);
}

// Retail: 0x0043bbc0
void DrawClientLocation()
{
    if (s_LocationCurrentRoomEntry == nullptr)
        return;
    CRoomRuntime* const runtime = s_LocationCurrentRoomEntry->Runtime;
    if (runtime == nullptr)
        return;
    runtime->Draw();
}

UniverseBaseID GetClientLocationCurrentBase()
{
    return s_LocationCurrentBase;
}

// Retail: 0x0043bc90
WorldObjectID GetClientLocationBaseSolarID()
{
    return s_LocationBaseSolarID;
}

// Retail: 0x0043bbe0
int GetClientCurrentBaseStridName()
{
    // No base is entered.
    LocationBaseEntry const* const entry = FindLocationBaseEntry(s_LocationCurrentBase);
    if (entry == nullptr)
        return 0;
    BaseData const* const base = entry->Base;
    if (base == nullptr)
        return 0;
    Universe::IBase const* const record = Universe::GetBase(base->GetBaseID());
    if (record == nullptr)
        return 0;
    return record->StridName;
}

BaseRoomID GetClientLocationCurrentRoom()
{
    return s_LocationCurrentRoom;
}

bool IsClientLocationInTransition()
{
    return s_LocationInTransition;
}

void SetClientLocationInTransition()
{
    s_LocationInTransition = true;
}
